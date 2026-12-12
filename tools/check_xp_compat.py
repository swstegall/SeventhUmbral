#!/usr/bin/env python3
"""Fail unless a PE executable can load on 32-bit x86 Windows XP SP3.

Checks the headers (PE32, i386, OS and subsystem version <= 5.1) and every
normal and delay loaded import against the reviewed allowlist next to this
file. Imports known to be newer than XP fail even if someone allowlists them.
"""

import argparse
import os
import re
import struct
import sys

MACHINE_I386 = 0x014C
MAGIC_PE32 = 0x010B
MAX_VERSION = (5, 1)
DIRECTORY_IMPORT = 1
DIRECTORY_DELAY_IMPORT = 13
DIRECTORY_CLR = 14

DEFAULT_ALLOWLIST = os.path.join(os.path.dirname(os.path.abspath(__file__)), "xp_imports_allowlist.txt")

# Symbols a toolchain upgrade is likely to pull in that XP SP3 (x86) does not export.
DENIED = {
	"kernel32.dll": r"GetTickCount64|.*SRWLock.*|.*ConditionVariable.*|InitOnce.*|.*Threadpool.*|"
		r"Create(Event|Mutex|Semaphore|WaitableTimer)Ex[AW]|CreateSymbolicLink[AW]|GetFinalPathNameByHandle[AW]|"
		r"GetFileInformationByHandleEx|SetFileInformationByHandle|CancelIoEx|CancelSynchronousIo|"
		r"InitializeCriticalSectionEx|FlsAlloc|FlsFree|FlsGetValue|FlsSetValue|GetLocaleInfoEx|CompareStringEx|"
		r"LCMapStringEx|GetUserDefaultLocaleName|QueryFullProcessImageName[AW]",
	"advapi32.dll": r"RegGetValue[AW]|RegDeleteTree[AW]|RegSetKeyValue[AW]",
	"user32.dll": r"ChangeWindowMessageFilter(Ex)?|SetProcessDPIAware|ShutdownBlockReason.*",
	"shell32.dll": r"SHGetKnownFolderPath|SHCreateItem.*|SHGetStockIconInfo",
	"comctl32.dll": r"TaskDialog(Indirect)?|LoadIconMetric",
	"ws2_32.dll": r"inet_ntop|inet_pton|InetNtopW|InetPtonW|WSAPoll|GetHostNameW",
	# XP's msvcrt.dll has none of the secure CRT (*_s) functions.
	"msvcrt.dll": r".*_s|strnlen|wcsnlen|_fseeki64|_ftelli64",
}


class PeError(Exception):
	pass


class PeImage:
	def __init__(self, data):
		self.data = data
		try:
			self._parse()
		except (struct.error, IndexError, ValueError):
			raise PeError("truncated or malformed PE file")

	def _unpack(self, fmt, offset):
		return struct.unpack_from("<" + fmt, self.data, offset)

	def _parse(self):
		if self.data[:2] != b"MZ":
			raise PeError("not a PE file (no MZ header)")
		pe = self._unpack("I", 0x3C)[0]
		if self.data[pe:pe + 4] != b"PE\0\0":
			raise PeError("not a PE file (no PE signature)")
		self.machine, section_count = self._unpack("HH", pe + 4)
		optional_size = self._unpack("H", pe + 20)[0]
		optional = pe + 24
		self.magic = self._unpack("H", optional)[0]
		self.os_version = self._unpack("HH", optional + 40)
		self.subsystem_version = self._unpack("HH", optional + 48)
		self.subsystem = self._unpack("H", optional + 68)[0]

		# PE32+ has a different layout. It is rejected on the magic alone.
		self.directories = []
		self.image_base = 0
		if self.magic == MAGIC_PE32:
			self.image_base = self._unpack("I", optional + 28)[0]
			count = self._unpack("I", optional + 92)[0]
			self.directories = [self._unpack("II", optional + 96 + 8 * i) for i in range(min(count, 16))]

		self.sections = []
		table = optional + optional_size
		for i in range(section_count):
			virtual_size, virtual_address, raw_size, raw_offset = self._unpack("IIII", table + 40 * i + 8)
			self.sections.append((virtual_address, max(virtual_size, raw_size), raw_offset, raw_size))

	def offset(self, rva):
		for virtual_address, size, raw_offset, raw_size in self.sections:
			if virtual_address <= rva < virtual_address + size:
				delta = rva - virtual_address
				if delta >= raw_size:
					break
				return raw_offset + delta
		raise PeError("address 0x%x is not backed by file data" % rva)

	def string(self, rva):
		start = self.offset(rva)
		end = self.data.index(b"\0", start)
		return self.data[start:end].decode("ascii", "replace")

	def directory_rva(self, index):
		if index < len(self.directories):
			return self.directories[index][0]
		return 0

	def _thunk_names(self, rva, bias):
		offset = self.offset(rva)
		while True:
			thunk = self._unpack("I", offset)[0]
			if thunk == 0:
				return
			if thunk & 0x80000000:
				yield "#%d" % (thunk & 0xFFFF)
			else:
				yield self.string(thunk - bias + 2)
			offset += 4

	def imports(self):
		"""Yields (dll, symbol, delayed). Ordinal imports are named #N."""
		rva = self.directory_rva(DIRECTORY_IMPORT)
		if rva:
			offset = self.offset(rva)
			while True:
				lookup, _, _, name, address = self._unpack("IIIII", offset)
				if name == 0:
					break
				for symbol in self._thunk_names(lookup or address, 0):
					yield self.string(name), symbol, False
				offset += 20

		rva = self.directory_rva(DIRECTORY_DELAY_IMPORT)
		if rva:
			offset = self.offset(rva)
			while True:
				attributes, name, _, _, names = self._unpack("IIIII", offset)
				if name == 0:
					break
				# Old descriptors hold virtual addresses instead of RVAs.
				bias = 0 if attributes & 1 else self.image_base
				for symbol in self._thunk_names(names - bias, bias):
					yield self.string(name - bias), symbol, True
				offset += 32


def load_allowlist(path):
	allowed = {}
	section = None
	with open(path, encoding="ascii") as stream:
		for number, line in enumerate(stream, 1):
			line = line.strip()
			if not line or line.startswith("#"):
				continue
			if line.startswith("[") and line.endswith("]"):
				section = line[1:-1].lower()
				allowed.setdefault(section, set())
				continue
			# An ordinal is written #N, so a trailing comment needs a space before its '#'.
			symbol = line.split(" #")[0].strip()
			if section is None:
				raise PeError("%s:%d: symbol outside a [dll] section" % (path, number))
			allowed[section].add(symbol)
	return allowed


def check(path, allowed):
	"""Returns a list of problems. An empty list means the file passed."""
	with open(path, "rb") as stream:
		image = PeImage(stream.read())

	problems = []
	if image.machine != MACHINE_I386:
		problems.append("machine is 0x%04x, not i386" % image.machine)
	if image.magic != MAGIC_PE32:
		problems.append("optional header magic is 0x%03x, not PE32" % image.magic)
		return problems
	for label, version in (("OS", image.os_version), ("subsystem", image.subsystem_version)):
		if version > MAX_VERSION:
			problems.append("%s version %d.%d is newer than 5.1" % ((label,) + version))
	if image.subsystem not in (2, 3):
		problems.append("subsystem %d is not Windows GUI or console" % image.subsystem)
	if image.directory_rva(DIRECTORY_CLR):
		problems.append("is a .NET image")

	for dll, symbol, delayed in image.imports():
		key = dll.lower()
		kind = "delay import" if delayed else "import"
		denied = DENIED.get(key)
		if denied and re.fullmatch(denied, symbol):
			problems.append("%s %s!%s does not exist on XP" % (kind, dll, symbol))
		elif key not in allowed:
			problems.append("%s %s!%s: DLL is not on the allowlist" % (kind, dll, symbol))
		elif symbol not in allowed[key]:
			problems.append("%s %s!%s is not on the allowlist" % (kind, dll, symbol))
	return problems


def main(argv=None):
	parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
	parser.add_argument("files", nargs="+", help="PE files to check")
	parser.add_argument("--allowlist", default=DEFAULT_ALLOWLIST)
	parser.add_argument("--list", action="store_true", help="print each file's imports instead of checking")
	arguments = parser.parse_args(argv)

	failed = False
	for path in arguments.files:
		try:
			if arguments.list:
				with open(path, "rb") as stream:
					for dll, symbol, _ in sorted(set(PeImage(stream.read()).imports())):
						print(dll, symbol)
				continue
			problems = check(path, load_allowlist(arguments.allowlist))
		except (OSError, PeError) as error:
			problems = [str(error)]
		if problems:
			failed = True
			print("FAIL %s" % path)
			for problem in problems:
				print("  " + problem)
		else:
			print("OK   %s is loadable on Windows XP SP3 x86 as far as headers and imports show" % path)
	return 1 if failed else 0


if __name__ == "__main__":
	sys.exit(main())
