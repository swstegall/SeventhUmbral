#pragma once

#include "BahamutApi.h"
#include <cstddef>
#include <map>
#include <memory>
#include <string>

//Shared between the client's translation units and its tests; not for UI code.
namespace BahamutApi
{
	namespace Internal
	{
		struct Url
		{
			bool				secure = false;
			std::string			host;			//IPv6 literals without brackets
			unsigned int		port = 0;
			std::string			path;			//No trailing slash, may be empty
		};

		bool					ParseUrl(const std::string&, Url&);
		bool					IsLoopbackHost(const std::string&);

		struct JsonValue
		{
			enum TYPE
			{
				TYPE_NULL,
				TYPE_BOOL,
				TYPE_NUMBER,
				TYPE_STRING,
				TYPE_ARRAY,
				TYPE_OBJECT,
			};
			typedef std::map<std::string, std::shared_ptr<JsonValue>> MemberMap;

			const JsonValue*	Find(const char*) const;
			const std::string*	FindString(const char*) const;

			TYPE				type = TYPE_NULL;
			std::string			string;
			MemberMap			members;		//Array elements are validated and discarded
		};

		bool					ParseJson(const std::string&, JsonValue&);
		void					AppendJsonString(std::string&, const std::string&);
		bool					IsValidUtf8(const std::string&);

		enum
		{
			MAX_HEADER_SIZE		= 16 * 1024,
			MAX_BODY_SIZE		= 64 * 1024,
			MAX_RESPONSE_SIZE	= 256 * 1024,
		};

		struct HttpResponse
		{
			int					status = 0;
			std::map<std::string, std::string>	headers;	//Lower case names
			std::string			body;
		};

		class CResponseParser
		{
		public:
			enum STATE
			{
				STATE_NEED_MORE,
				STATE_COMPLETE,
				STATE_FAILED,
			};

			~CResponseParser();

			STATE				Feed(const char*, size_t);
			STATE				Finish(bool cleanClose);
			const HttpResponse&	GetResponse() const;

		private:
			enum PHASE
			{
				PHASE_HEADERS,
				PHASE_LENGTH_BODY,
				PHASE_CLOSE_BODY,
				PHASE_CHUNK_SIZE,
				PHASE_CHUNK_DATA,
				PHASE_CHUNK_END,
				PHASE_TRAILERS,
				PHASE_DONE,
				PHASE_ERROR,
			};

			bool				Step();
			bool				ReadHeaders();
			bool				ReadLine(std::string&);
			bool				Fail();

			PHASE				m_phase = PHASE_HEADERS;
			std::string			m_data;
			size_t				m_position = 0;
			size_t				m_total = 0;
			size_t				m_remaining = 0;
			HttpResponse		m_response;
		};

		struct TlsOptions
		{
			bool				useBuiltinAnchors = true;
			bool				useAnchorFile = true;		//cacert.pem next to the executable
			std::string			extraAnchorsPem;
		};

		std::string				BuildRequest(const char* method, const Url&, const char* resource, const std::string& body);
		bool					Exchange(const Url&, const std::string& request, const TlsOptions&, HttpResponse&, std::string& error);

		const char*				GetBuiltinAnchorsPem();

		std::string				CheckNewUsername(const std::string&);	//Empty when acceptable
		std::string				CheckNewPassword(const std::string&);

		Result					InterpretLogin(const HttpResponse&, const std::string& username);
		Result					InterpretCreateAccount(const HttpResponse&, const std::string& username);

		void					SecureWipe(void*, size_t);
		void					SecureWipe(std::string&);
	}
}
