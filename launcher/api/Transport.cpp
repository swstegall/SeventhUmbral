#ifdef _WIN32
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0501
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <wincrypt.h>
#else
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <poll.h>
#include <stdio.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>
#endif
#include <stdint.h>
#include "ApiInternal.h"
#include "mbedtls/net_sockets.h"
#include "mbedtls/ssl.h"
#include "mbedtls/x509_crt.h"

using namespace BahamutApi::Internal;

namespace
{
	const uint32_t CONNECT_TIMEOUT_MS = 10000;
	const uint32_t EXCHANGE_TIMEOUT_MS = 30000;
	const size_t MAX_ANCHOR_FILE = 1024 * 1024;

#ifdef _WIN32
	typedef SOCKET SocketType;
	const SocketType INVALID_SOCKET_VALUE = INVALID_SOCKET;
#else
	typedef int SocketType;
	const SocketType INVALID_SOCKET_VALUE = -1;
#endif

	uint32_t GetMilliseconds()
	{
#ifdef _WIN32
		return GetTickCount();
#else
		timespec now = {};
		clock_gettime(CLOCK_MONOTONIC, &now);
		return static_cast<uint32_t>((static_cast<uint64_t>(now.tv_sec) * 1000) + (now.tv_nsec / 1000000));
#endif
	}

	class CDeadline
	{
	public:
		CDeadline(uint32_t duration)
		: m_start(GetMilliseconds())
		, m_duration(duration)
		{

		}

		//Unsigned difference survives the tick counter wrapping
		uint32_t GetRemaining() const
		{
			uint32_t elapsed = GetMilliseconds() - m_start;
			return (elapsed >= m_duration) ? 0 : (m_duration - elapsed);
		}

	private:
		uint32_t	m_start;
		uint32_t	m_duration;
	};

	class CSocketLibrary
	{
	public:
		CSocketLibrary()
		{
#ifdef _WIN32
			WSADATA data = {};
			m_ready = (WSAStartup(MAKEWORD(2, 2), &data) == 0);
#else
			m_ready = true;
#endif
		}

		~CSocketLibrary()
		{
#ifdef _WIN32
			if(m_ready) WSACleanup();
#endif
		}

		bool IsReady() const
		{
			return m_ready;
		}

	private:
		bool	m_ready = false;
	};

	class CSocket
	{
	public:
		~CSocket()
		{
			Reset();
		}

		void Reset(SocketType handle = INVALID_SOCKET_VALUE)
		{
			if(m_handle != INVALID_SOCKET_VALUE)
			{
#ifdef _WIN32
				closesocket(m_handle);
#else
				close(m_handle);
#endif
			}
			m_handle = handle;
		}

		SocketType Get() const
		{
			return m_handle;
		}

	private:
		SocketType	m_handle = INVALID_SOCKET_VALUE;
	};

	bool SetNonBlocking(SocketType handle)
	{
#ifdef _WIN32
		u_long enabled = 1;
		return ioctlsocket(handle, FIONBIO, &enabled) == 0;
#else
		int flags = fcntl(handle, F_GETFL, 0);
		return (flags >= 0) && (fcntl(handle, F_SETFL, flags | O_NONBLOCK) == 0);
#endif
	}

	bool WouldBlock()
	{
#ifdef _WIN32
		int error = WSAGetLastError();
		return (error == WSAEWOULDBLOCK) || (error == WSAEINPROGRESS);
#else
		return (errno == EAGAIN) || (errno == EWOULDBLOCK) || (errno == EINPROGRESS) || (errno == EINTR);
#endif
	}

	//False on timeout or poll failure. A failed connect counts as ready.
	bool WaitForSocket(SocketType handle, bool forWrite, uint32_t timeout)
	{
		if(timeout == 0) return false;
#ifdef _WIN32
		fd_set ready;
		fd_set failed;
		FD_ZERO(&ready);
		FD_ZERO(&failed);
		FD_SET(handle, &ready);
		FD_SET(handle, &failed);
		timeval value = {};
		value.tv_sec = timeout / 1000;
		value.tv_usec = (timeout % 1000) * 1000;
		return select(0, forWrite ? nullptr : &ready, forWrite ? &ready : nullptr, &failed, &value) > 0;
#else
		pollfd entry = {};
		entry.fd = handle;
		entry.events = forWrite ? POLLOUT : POLLIN;
		return poll(&entry, 1, static_cast<int>(timeout)) > 0;
#endif
	}

	bool Connect(const Url& url, const CDeadline& deadline, CSocket& result, std::string& error)
	{
		addrinfo hints = {};
		hints.ai_family = AF_UNSPEC;
		hints.ai_socktype = SOCK_STREAM;
		hints.ai_protocol = IPPROTO_TCP;

		addrinfo* addresses = nullptr;
		if(getaddrinfo(url.host.c_str(), std::to_string(url.port).c_str(), &hints, &addresses) != 0)
		{
			error = "Could not find the server " + url.host + ". Check the server address and your network connection.";
			return false;
		}
		std::unique_ptr<addrinfo, decltype(&freeaddrinfo)> addressList(addresses, &freeaddrinfo);

		bool timedOut = false;
		for(auto address = addresses; address != nullptr; address = address->ai_next)
		{
			result.Reset(socket(address->ai_family, address->ai_socktype, address->ai_protocol));
			if(result.Get() == INVALID_SOCKET_VALUE || !SetNonBlocking(result.Get())) continue;

			if(connect(result.Get(), address->ai_addr, static_cast<int>(address->ai_addrlen)) == 0) return true;
			if(!WouldBlock()) continue;

			uint32_t remaining = deadline.GetRemaining();
			uint32_t timeout = (remaining < CONNECT_TIMEOUT_MS) ? remaining : CONNECT_TIMEOUT_MS;
			if(!WaitForSocket(result.Get(), true, timeout))
			{
				timedOut = true;
				continue;
			}

			int socketError = 0;
			socklen_t socketErrorSize = sizeof(socketError);
			if(getsockopt(result.Get(), SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&socketError), &socketErrorSize) == 0 && socketError == 0)
			{
				return true;
			}
		}

		result.Reset();
		error = timedOut ? "Timed out connecting to " : "Could not connect to ";
		error += url.host + " on port " + std::to_string(url.port) + ". The server may be offline.";
		return false;
	}

	int SendBytes(SocketType handle, const char* data, size_t size)
	{
#ifdef _WIN32
		return send(handle, data, static_cast<int>(size), 0);
#else
		return static_cast<int>(send(handle, data, size, MSG_NOSIGNAL));
#endif
	}

	int ReceiveBytes(SocketType handle, char* data, size_t size)
	{
		return static_cast<int>(recv(handle, data, static_cast<int>(size), 0));
	}

	int BioSend(void* context, const unsigned char* data, size_t size)
	{
		auto handle = *static_cast<SocketType*>(context);
		int result = SendBytes(handle, reinterpret_cast<const char*>(data), size);
		if(result >= 0) return result;
		return WouldBlock() ? MBEDTLS_ERR_SSL_WANT_WRITE : MBEDTLS_ERR_NET_SEND_FAILED;
	}

	int BioReceive(void* context, unsigned char* data, size_t size)
	{
		auto handle = *static_cast<SocketType*>(context);
		int result = ReceiveBytes(handle, reinterpret_cast<char*>(data), size);
		if(result >= 0) return result;
		return WouldBlock() ? MBEDTLS_ERR_SSL_WANT_READ : MBEDTLS_ERR_NET_RECV_FAILED;
	}

	class CRandom
	{
	public:
		CRandom()
		{
#ifdef _WIN32
			//CryptGenRandom rather than BCrypt, which Windows XP lacks
			m_ready = CryptAcquireContextW(&m_provider, nullptr, nullptr, PROV_RSA_FULL, CRYPT_VERIFYCONTEXT) != FALSE;
#else
			m_file = fopen("/dev/urandom", "rb");
			m_ready = (m_file != nullptr);
#endif
		}

		~CRandom()
		{
#ifdef _WIN32
			if(m_ready) CryptReleaseContext(m_provider, 0);
#else
			if(m_file != nullptr) fclose(m_file);
#endif
		}

		bool IsReady() const
		{
			return m_ready;
		}

		static int Generate(void* context, unsigned char* output, size_t size)
		{
			auto random = static_cast<CRandom*>(context);
#ifdef _WIN32
			bool generated = CryptGenRandom(random->m_provider, static_cast<DWORD>(size), output) != FALSE;
#else
			bool generated = fread(output, 1, size, random->m_file) == size;
#endif
			return generated ? 0 : MBEDTLS_ERR_SSL_HW_ACCEL_FAILED;
		}

	private:
#ifdef _WIN32
		HCRYPTPROV	m_provider = 0;
#else
		FILE*		m_file = nullptr;
#endif
		bool		m_ready = false;
	};

	//Contents of cacert.pem next to the executable, empty if there is none.
	std::string ReadAnchorFile()
	{
		std::string contents;
		char buffer[4096];
#ifdef _WIN32
		wchar_t modulePath[1024];
		DWORD length = GetModuleFileNameW(nullptr, modulePath, 1024);
		if(length == 0 || length >= 1024) return contents;
		std::wstring path(modulePath, length);
		size_t separator = path.find_last_of(L"\\/");
		if(separator == std::wstring::npos) return contents;
		path.resize(separator + 1);
		path += L"cacert.pem";

		HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
		if(file == INVALID_HANDLE_VALUE) return contents;
		DWORD amount = 0;
		while(contents.size() < MAX_ANCHOR_FILE && ReadFile(file, buffer, sizeof(buffer), &amount, nullptr) && amount != 0)
		{
			contents.append(buffer, amount);
		}
		CloseHandle(file);
#else
		char modulePath[4096];
		ssize_t length = readlink("/proc/self/exe", modulePath, sizeof(modulePath));
		if(length <= 0 || length >= static_cast<ssize_t>(sizeof(modulePath))) return contents;
		std::string path(modulePath, length);
		path.resize(path.find_last_of('/') + 1);
		path += "cacert.pem";

		FILE* file = fopen(path.c_str(), "rb");
		if(file == nullptr) return contents;
		size_t amount = 0;
		while(contents.size() < MAX_ANCHOR_FILE && (amount = fread(buffer, 1, sizeof(buffer), file)) != 0)
		{
			contents.append(buffer, amount);
		}
		fclose(file);
#endif
		return contents;
	}

	//A positive result from the parser means some entries of a bundle were skipped, which is fine.
	void AddAnchors(mbedtls_x509_crt& chain, const std::string& pem)
	{
		if(pem.empty()) return;
		mbedtls_x509_crt_parse(&chain, reinterpret_cast<const unsigned char*>(pem.c_str()), pem.size() + 1);
	}

	std::string DescribeTlsFailure(const Url& url, int result, uint32_t flags)
	{
		if(flags != 0 && flags != static_cast<uint32_t>(-1))
		{
			if(flags & (MBEDTLS_X509_BADCERT_EXPIRED | MBEDTLS_X509_BADCERT_FUTURE))
			{
				return "The security certificate of " + url.host + " is expired or not yet valid. "
					"Check that your PC's date and time are correct, then try again.";
			}
			if(flags & MBEDTLS_X509_BADCERT_CN_MISMATCH)
			{
				return "The security certificate does not match the server name " + url.host + ".";
			}
			if(flags & MBEDTLS_X509_BADCERT_NOT_TRUSTED)
			{
				return "The security certificate of " + url.host + " is not signed by a trusted authority. "
					"For a private server, put its CA certificate in cacert.pem next to the launcher.";
			}
			return "The security certificate of " + url.host + " was rejected.";
		}

		char code[16];
		snprintf(code, sizeof(code), "-0x%04X", static_cast<unsigned int>(-result));
		return "Could not establish a secure connection to " + url.host + " (TLS error " + code + ").";
	}

	class CConnection
	{
	public:
		CConnection(const Url& url)
		: m_url(url)
		, m_deadline(EXCHANGE_TIMEOUT_MS)
		{
			mbedtls_ssl_init(&m_ssl);
			mbedtls_ssl_config_init(&m_config);
			mbedtls_x509_crt_init(&m_anchors);
		}

		~CConnection()
		{
			mbedtls_ssl_free(&m_ssl);
			mbedtls_ssl_config_free(&m_config);
			mbedtls_x509_crt_free(&m_anchors);
		}

		bool Open(const TlsOptions& options, std::string& error)
		{
			if(!m_library.IsReady())
			{
				error = "Could not initialize Windows networking.";
				return false;
			}
			if(!Connect(m_url, m_deadline, m_socket, error)) return false;
			m_handle = m_socket.Get();
			return !m_url.secure || Handshake(options, error);
		}

		bool Send(const std::string& data, std::string& error)
		{
			size_t sent = 0;
			while(sent < data.size())
			{
				int result = 0;
				if(m_url.secure)
				{
					result = mbedtls_ssl_write(&m_ssl, reinterpret_cast<const unsigned char*>(data.data()) + sent, data.size() - sent);
				}
				else
				{
					result = SendBytes(m_handle, data.data() + sent, data.size() - sent);
					if(result < 0 && WouldBlock()) result = MBEDTLS_ERR_SSL_WANT_WRITE;
				}

				if(result > 0)
				{
					sent += result;
				}
				else if(result != MBEDTLS_ERR_SSL_WANT_READ && result != MBEDTLS_ERR_SSL_WANT_WRITE)
				{
					error = "The connection to " + m_url.host + " was lost while sending the request.";
					return false;
				}
				else if(!Wait(result))
				{
					error = "Timed out sending the request to " + m_url.host + ".";
					return false;
				}
			}
			return true;
		}

		bool Receive(HttpResponse& response, std::string& error)
		{
			CResponseParser parser;
			char buffer[4096];
			auto state = CResponseParser::STATE_NEED_MORE;
			while(state == CResponseParser::STATE_NEED_MORE)
			{
				//Checked here too so a trickling server cannot outlast the deadline
				if(m_deadline.GetRemaining() == 0)
				{
					error = "Timed out waiting for a reply from " + m_url.host + ".";
					return false;
				}

				int result = 0;
				bool cleanClose = false;
				if(m_url.secure)
				{
					result = mbedtls_ssl_read(&m_ssl, reinterpret_cast<unsigned char*>(buffer), sizeof(buffer));
					if(result == MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY)
					{
						cleanClose = true;
						result = 0;
					}
				}
				else
				{
					result = ReceiveBytes(m_handle, buffer, sizeof(buffer));
					cleanClose = (result == 0);
					if(result < 0 && WouldBlock()) result = MBEDTLS_ERR_SSL_WANT_READ;
				}

				if(result > 0)
				{
					state = parser.Feed(buffer, result);
				}
				else if(result == 0)
				{
					state = parser.Finish(cleanClose);
				}
				else if(result != MBEDTLS_ERR_SSL_WANT_READ && result != MBEDTLS_ERR_SSL_WANT_WRITE)
				{
					state = parser.Finish(false);
				}
				else if(!Wait(result))
				{
					error = "Timed out waiting for a reply from " + m_url.host + ".";
					return false;
				}
			}
			SecureWipe(buffer, sizeof(buffer));

			if(state != CResponseParser::STATE_COMPLETE)
			{
				error = "The reply from " + m_url.host + " was incomplete or invalid.";
				return false;
			}
			response = parser.GetResponse();
			return true;
		}

	private:
		bool Wait(int want)
		{
			return WaitForSocket(m_handle, want == MBEDTLS_ERR_SSL_WANT_WRITE, m_deadline.GetRemaining());
		}

		bool Handshake(const TlsOptions& options, std::string& error)
		{
			if(!m_random.IsReady())
			{
				error = "Could not initialize the system random number generator.";
				return false;
			}

			if(options.useBuiltinAnchors) AddAnchors(m_anchors, GetBuiltinAnchorsPem());
			if(options.useAnchorFile) AddAnchors(m_anchors, ReadAnchorFile());
			AddAnchors(m_anchors, options.extraAnchorsPem);

			int result = mbedtls_ssl_config_defaults(&m_config, MBEDTLS_SSL_IS_CLIENT,
				MBEDTLS_SSL_TRANSPORT_STREAM, MBEDTLS_SSL_PRESET_DEFAULT);
			if(result == 0)
			{
				mbedtls_ssl_conf_authmode(&m_config, MBEDTLS_SSL_VERIFY_REQUIRED);
				mbedtls_ssl_conf_min_version(&m_config, MBEDTLS_SSL_MAJOR_VERSION_3, MBEDTLS_SSL_MINOR_VERSION_3);
				mbedtls_ssl_conf_ca_chain(&m_config, &m_anchors, nullptr);
				mbedtls_ssl_conf_rng(&m_config, &CRandom::Generate, &m_random);
				result = mbedtls_ssl_setup(&m_ssl, &m_config);
			}
			if(result == 0)
			{
				//Sets both SNI and the name the certificate must match
				result = mbedtls_ssl_set_hostname(&m_ssl, m_url.host.c_str());
			}
			if(result != 0)
			{
				error = DescribeTlsFailure(m_url, result, 0);
				return false;
			}

			mbedtls_ssl_set_bio(&m_ssl, &m_handle, &BioSend, &BioReceive, nullptr);

			while((result = mbedtls_ssl_handshake(&m_ssl)) != 0)
			{
				if(result != MBEDTLS_ERR_SSL_WANT_READ && result != MBEDTLS_ERR_SSL_WANT_WRITE)
				{
					error = DescribeTlsFailure(m_url, result, mbedtls_ssl_get_verify_result(&m_ssl));
					return false;
				}
				if(!Wait(result))
				{
					error = "Timed out during the secure handshake with " + m_url.host + ".";
					return false;
				}
			}

			uint32_t flags = mbedtls_ssl_get_verify_result(&m_ssl);
			if(flags != 0)
			{
				error = DescribeTlsFailure(m_url, MBEDTLS_ERR_X509_CERT_VERIFY_FAILED, flags);
				return false;
			}
			return true;
		}

		const Url&			m_url;
		CDeadline			m_deadline;
		CSocketLibrary		m_library;
		CSocket				m_socket;		//Declared after the library so it closes first
		CRandom				m_random;
		SocketType			m_handle = INVALID_SOCKET_VALUE;
		mbedtls_ssl_context	m_ssl;
		mbedtls_ssl_config	m_config;
		mbedtls_x509_crt	m_anchors;
	};
}

bool BahamutApi::Internal::Exchange(const Url& url, const std::string& request, const TlsOptions& options, HttpResponse& response, std::string& error)
{
	CConnection connection(url);
	return connection.Open(options, error) && connection.Send(request, error) && connection.Receive(response, error);
}
