#!/usr/bin/env python3
"""Self test for check_xp_compat.py.

The synthetic images need nothing but Python. The compiled cases also need the
i686 mingw-w64 compiler and are skipped, visibly, without it.
"""

import os
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import check_xp_compat as checker  # noqa: E402

COMPILER = shutil.which("i686-w64-mingw32-gcc")
SECTION_RVA = 0x1000
SECTION_OFFSET = 0x200
IMAGE_BASE = 0x400000


def build_pe(imports=None, delay_imports=None, machine=0x014C, magic=0x010B,
		os_version=(5, 1), subsystem_version=(5, 1), delay_uses_va=False):
	"""Returns a minimal PE image with one section holding the import tables."""
	body = bytearray()

	def place(blob):
		while len(body) % 4:
			body.append(0)
		rva = SECTION_RVA + len(body)
		body.extend(blob)
		return rva

	def thunks(symbols, bias):
		entries = []
		for symbol in symbols:
			if symbol.startswith("#"):
				entries.append(0x80000000 | int(symbol[1:]))
			else:
				entries.append(bias + place(b"\0\0" + symbol.encode() + b"\0"))
		return place(struct.pack("<%dI" % (len(entries) + 1), *(entries + [0])))

	directories = [(0, 0)] * 16
	if imports:
		descriptors = b""
		for dll, symbols in imports.items():
			table = thunks(symbols, 0)
			descriptors += struct.pack("<IIIII", table, 0, 0, place(dll.encode() + b"\0"), table)
		directories[1] = (place(descriptors + bytes(20)), len(descriptors) + 20)
	if delay_imports:
		bias = IMAGE_BASE if delay_uses_va else 0
		descriptors = b""
		for dll, symbols in delay_imports.items():
			table = bias + thunks(symbols, bias)
			name = bias + place(dll.encode() + b"\0")
			descriptors += struct.pack("<8I", 0 if delay_uses_va else 1, name, 0, table, table, 0, 0, 0)
		directories[13] = (place(descriptors + bytes(32)), len(descriptors) + 32)

	optional = bytearray(224)
	struct.pack_into("<H", optional, 0, magic)
	struct.pack_into("<I", optional, 28, IMAGE_BASE)
	struct.pack_into("<HH", optional, 40, *os_version)
	struct.pack_into("<HH", optional, 48, *subsystem_version)
	struct.pack_into("<H", optional, 68, 2)
	struct.pack_into("<I", optional, 92, 16)
	for i, directory in enumerate(directories):
		struct.pack_into("<II", optional, 96 + 8 * i, *directory)

	header = bytearray(b"MZ" + bytes(0x3A) + struct.pack("<I", 0x40))
	header += b"PE\0\0" + struct.pack("<HHIIIHH", machine, 1, 0, 0, 0, len(optional), 0x0102)
	header += optional
	header += b".rdata\0\0" + struct.pack("<IIII", len(body), SECTION_RVA, len(body), SECTION_OFFSET) + bytes(16)
	header += bytes(SECTION_OFFSET - len(header))
	return bytes(header + body)


class SyntheticImageTest(unittest.TestCase):
	def problems(self, **kwargs):
		allowed = {"kernel32.dll": {"ExitProcess", "GetTickCount", "GetTickCount64"}, "msvcrt.dll": {"malloc", "fopen_s"}}
		with tempfile.TemporaryDirectory() as directory:
			path = os.path.join(directory, "image.exe")
			with open(path, "wb") as stream:
				stream.write(build_pe(**kwargs))
			return checker.check(path, allowed)

	def assert_rejected(self, fragment, **kwargs):
		problems = self.problems(**kwargs)
		self.assertTrue(any(fragment in problem for problem in problems), problems)

	def test_accepts_allowed_imports(self):
		self.assertEqual(self.problems(imports={"KERNEL32.dll": ["ExitProcess", "GetTickCount"], "msvcrt.dll": ["malloc"]}), [])

	def test_rejects_vista_api_even_when_allowlisted(self):
		self.assert_rejected("GetTickCount64 does not exist on XP", imports={"KERNEL32.dll": ["ExitProcess", "GetTickCount64"]})

	def test_rejects_secure_crt_even_when_allowlisted(self):
		self.assert_rejected("fopen_s does not exist on XP", imports={"msvcrt.dll": ["fopen_s"]})

	def test_rejects_unreviewed_symbol(self):
		self.assert_rejected("is not on the allowlist", imports={"KERNEL32.dll": ["Sleep"]})

	def test_rejects_unreviewed_dll(self):
		self.assert_rejected("DLL is not on the allowlist", imports={"bcrypt.dll": ["BCryptGenRandom"]})

	def test_rejects_ordinal(self):
		self.assert_rejected("#12 is not on the allowlist", imports={"KERNEL32.dll": ["#12"]})

	def test_rejects_delay_import(self):
		for uses_va in (False, True):
			self.assert_rejected("delay import KERNEL32.dll!GetTickCount64",
				delay_imports={"KERNEL32.dll": ["GetTickCount64"]}, delay_uses_va=uses_va)

	def test_rejects_newer_versions(self):
		self.assert_rejected("OS version 6.0", os_version=(6, 0))
		self.assert_rejected("subsystem version 5.2", subsystem_version=(5, 2))

	def test_rejects_other_architectures(self):
		self.assert_rejected("not i386", machine=0x8664)
		self.assert_rejected("not PE32", magic=0x020B)

	def test_rejects_non_pe(self):
		with tempfile.TemporaryDirectory() as directory:
			path = os.path.join(directory, "image.exe")
			for content in (b"", b"#!/bin/sh\n", b"MZ" + bytes(10)):
				with open(path, "wb") as stream:
					stream.write(content)
				with self.assertRaises(checker.PeError):
					checker.check(path, {})


@unittest.skipUnless(COMPILER, "i686-w64-mingw32-gcc not found")
class CompiledImageTest(unittest.TestCase):
	# -municode matches the launcher, so the CRT startup imports are the reviewed ones.
	XP_FLAGS = ["-municode", "-Wl,--major-os-version,5,--minor-os-version,1,--major-subsystem-version,5,--minor-subsystem-version,1"]

	def run_checker(self, source):
		with tempfile.TemporaryDirectory() as directory:
			source_path = os.path.join(directory, "fixture.c")
			with open(source_path, "w") as stream:
				stream.write(source)
			executable = os.path.join(directory, "fixture.exe")
			subprocess.run([COMPILER, "-D_WIN32_WINNT=0x0600", source_path, "-o", executable] + self.XP_FLAGS, check=True)
			return subprocess.run([sys.executable, checker.__file__, executable], capture_output=True, text=True)

	def test_accepts_xp_program(self):
		result = self.run_checker("#include <windows.h>\nint wmain(void) { return (int)GetTickCount(); }\n")
		self.assertEqual(result.returncode, 0, result.stdout)

	def test_rejects_program_importing_vista_api(self):
		result = self.run_checker("#include <windows.h>\nint wmain(void) { return (int)GetTickCount64(); }\n")
		self.assertEqual(result.returncode, 1, result.stdout)
		self.assertIn("GetTickCount64 does not exist on XP", result.stdout)


if __name__ == "__main__":
	unittest.main(verbosity=2)
