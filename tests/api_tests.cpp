//Tests for launcher/api. Run through run_api_tests.sh.
#include "ApiInternal.h"
#include <cstdio>
#include <cstring>
#include <ctime>
#include <fstream>
#include <iterator>
#include <vector>

using namespace BahamutApi;
using namespace BahamutApi::Internal;

static int g_checks = 0;
static int g_failures = 0;

#define CHECK(condition) Check((condition), #condition, __LINE__)
#define CHECK_RESULT(result, expectedOk, expectedStatus, fragment) \
	CheckResult((result), (expectedOk), (expectedStatus), (fragment), __LINE__)

static void Check(bool passed, const char* text, int line)
{
	g_checks++;
	if(!passed)
	{
		g_failures++;
		printf("FAIL line %d: %s\n", line, text);
	}
}

static void CheckResult(const Result& result, bool ok, int status, const char* fragment, int line)
{
	bool passed = (result.ok == ok) && (result.httpStatus == status) &&
		(result.error.find(fragment) != std::string::npos);
	g_checks++;
	if(!passed)
	{
		g_failures++;
		printf("FAIL line %d: ok=%d status=%d error=\"%s\" (wanted ok=%d status=%d containing \"%s\")\n",
			line, result.ok ? 1 : 0, result.httpStatus, result.error.c_str(), ok ? 1 : 0, status, fragment);
	}
}

static const char* GOOD_SESSION_ID = "0123456789abcdef0123456789abcdef0123456789abcdef01234567";

static HttpResponse MakeResponse(int status, const std::string& body, const std::string& retryAfter = std::string())
{
	HttpResponse response;
	response.status = status;
	response.body = body;
	if(!retryAfter.empty()) response.headers["retry-after"] = retryAfter;
	return response;
}

static std::string Envelope(const char* code, const char* message)
{
	return std::string("{\"error\":{\"code\":\"") + code + "\",\"message\":\"" + message + "\"}}";
}

//Feeds the input in pieces of the given size, then closes.
static CResponseParser::STATE ParseResponse(const std::string& input, size_t step, HttpResponse& response, bool cleanClose = true)
{
	CResponseParser parser;
	auto state = CResponseParser::STATE_NEED_MORE;
	for(size_t i = 0; i < input.size() && state == CResponseParser::STATE_NEED_MORE; i += step)
	{
		size_t amount = (input.size() - i < step) ? (input.size() - i) : step;
		state = parser.Feed(input.data() + i, amount);
	}
	if(state == CResponseParser::STATE_NEED_MORE) state = parser.Finish(cleanClose);
	response = parser.GetResponse();
	return state;
}

static void TestUrls()
{
	Url url;
	CHECK(ParseUrl("https://bahamut.stegall.me:443/api/v1", url));
	CHECK(url.secure && url.host == "bahamut.stegall.me" && url.port == 443 && url.path == "/api/v1");
	CHECK(ParseUrl("HTTPS://Example.test/api/v1///", url));
	CHECK(url.secure && url.host == "Example.test" && url.port == 443 && url.path == "/api/v1");
	CHECK(ParseUrl("http://127.0.0.1:8080/api/v1/", url));
	CHECK(!url.secure && url.port == 8080 && url.path == "/api/v1");
	CHECK(ParseUrl("http://[::1]:8080/api/v1", url));
	CHECK(url.host == "::1" && url.port == 8080);
	CHECK(ParseUrl("http://localhost", url));
	CHECK(url.port == 80 && url.path.empty());

	const char* bad[] =
	{
		"", "bahamut.stegall.me", "ftp://host/api", "https://", "https:///api", "https://host:/api",
		"https://host:0/", "https://host:65536/", "https://host:12a/", "https://host:-1/",
		"https://user@host/api", "https://user:pass@host/api", "https://ho st/api", "https://host/a b",
		"https://host/api\r\nX-Injected: 1", "https://host/api?x=1", "https://host/api#x",
		"https://[::1/api", "https://[::1]x/api", "https://[zz]/", "https://h\xC3\xA9/",
	};
	for(const char* text : bad)
	{
		bool parsed = ParseUrl(text, url);
		if(parsed) printf("accepted bad url: %s\n", text);
		CHECK(!parsed);
	}
	CHECK(!ParseUrl("https://" + std::string(254, 'a') + "/", url));
	CHECK(!ParseUrl(std::string("https://host\0.evil/", 19), url));

	CHECK(IsLoopbackHost("127.0.0.1") && IsLoopbackHost("localhost") && IsLoopbackHost("LocalHost") && IsLoopbackHost("::1"));
	CHECK(!IsLoopbackHost("127.0.0.2") && !IsLoopbackHost("localhost.example") && !IsLoopbackHost("bahamut.stegall.me"));
	CHECK(!IsLoopbackHost("2001:db8::1") && !IsLoopbackHost("0.0.0.0"));
}

static void TestJson()
{
	JsonValue document;
	CHECK(ParseJson("{\"a\":\"b\",\"n\":-12.5e+3,\"t\":true,\"f\":false,\"z\":null,\"l\":[1,\"x\",{}],\"o\":{\"k\":\"v\"}}", document));
	CHECK(document.FindString("a") && *document.FindString("a") == "b");
	CHECK(document.FindString("n") == nullptr && document.FindString("missing") == nullptr);
	CHECK(document.Find("o") && document.Find("o")->FindString("k") && *document.Find("o")->FindString("k") == "v");

	CHECK(ParseJson(" {\"e\":\"\\\"\\\\\\/\\b\\f\\n\\r\\t\\u0041\\u00e9\\u20AC\\uD83D\\uDE00\"} \r\n", document));
	CHECK(document.FindString("e") && *document.FindString("e") ==
		"\"\\/\b\f\n\r\tA\xC3\xA9\xE2\x82\xAC\xF0\x9F\x98\x80");

	CHECK(ParseJson("{\"a\":\"first\",\"a\":\"last\"}", document));
	CHECK(*document.FindString("a") == "last");

	const char* bad[] =
	{
		"", "{", "}", "{\"a\"}", "{\"a\":}", "{\"a\":1,}", "[1,]", "{a:1}", "{'a':1}", "{\"a\":1}x",
		"{\"a\":01}", "{\"a\":1.}", "{\"a\":.5}", "{\"a\":+1}", "{\"a\":tru}", "{\"a\":NaN}",
		"{\"a\":\"\\x\"}", "{\"a\":\"\\u12\"}", "{\"a\":\"\\uD800\"}", "{\"a\":\"\\uDC00\"}",
		"{\"a\":\"\\uD800\\u0041\"}", "{\"a\":\"unterminated", "{\"a\":\"line\nbreak\"}",
		"{\"a\":\"\xC0\xAF\"}", "{\"a\":\"\xED\xA0\x80\"}", "{\"a\":\"\xF5\x80\x80\x80\"}", "{\"a\":\"\xE2\x82\"}",
		"<html></html>",
	};
	for(const char* text : bad)
	{
		bool parsed = ParseJson(text, document);
		if(parsed) printf("accepted bad json: %s\n", text);
		CHECK(!parsed);
	}
	CHECK(!ParseJson(std::string("{}\0", 3), document));
	CHECK(!ParseJson(std::string(60000, '['), document));
	CHECK(!ParseJson(std::string(60000, '{'), document));
	CHECK(ParseJson(std::string(30, '[') + std::string(30, ']'), document));
	CHECK(!ParseJson(std::string(40, '[') + std::string(40, ']'), document));

	std::string encoded;
	std::string raw = std::string("q\"b\\s/n\nc\x01\x1f", 11) + std::string("\0", 1) + "\xC3\xA9";
	AppendJsonString(encoded, raw);
	CHECK(encoded == "\"q\\\"b\\\\s/n\\u000ac\\u0001\\u001f\\u0000\xC3\xA9\"");
	CHECK(ParseJson("{\"r\":" + encoded + "}", document));
	CHECK(document.FindString("r") && *document.FindString("r") == raw);
}

static void TestResponseParser()
{
	HttpResponse response;
	const std::string plain = "HTTP/1.1 201 Created\r\nContent-Type: application/json\r\nContent-Length: 4\r\n\r\nbodyEXTRA";
	const std::string chunked = "HTTP/1.1 200 OK\r\nTransfer-Encoding: Chunked\r\n\r\n4;ext=1\r\nWiki\r\nA\r\npedia in c\r\n0\r\nX-Trailer: 1\r\n\r\n";
	const std::string closed = "HTTP/1.0 200 OK\r\nServer: x\r\n\r\nuntil close";
	const std::string interim = "HTTP/1.1 100 Continue\r\n\r\nHTTP/1.1 429 Too Many Requests\r\nRETRY-AFTER:  30 \r\nContent-Length: 0\r\n\r\n";
	size_t steps[] = { 1, 2, 3, 7, 4096 };
	for(size_t step : steps)
	{
		CHECK(ParseResponse(plain, step, response) == CResponseParser::STATE_COMPLETE);
		CHECK(response.status == 201 && response.body == "body");
		CHECK(response.headers["content-type"] == "application/json");

		CHECK(ParseResponse(chunked, step, response) == CResponseParser::STATE_COMPLETE);
		CHECK(response.status == 200 && response.body == "Wikipedia in c");

		CHECK(ParseResponse(closed, step, response) == CResponseParser::STATE_COMPLETE);
		CHECK(response.body == "until close");
		CHECK(ParseResponse(closed, step, response, false) == CResponseParser::STATE_FAILED);

		CHECK(ParseResponse(interim, step, response) == CResponseParser::STATE_COMPLETE);
		CHECK(response.status == 429 && response.headers["retry-after"] == "30" && response.body.empty());
	}

	CHECK(ParseResponse("HTTP/1.1 204 No Content\r\n\r\n", 4096, response) == CResponseParser::STATE_COMPLETE);
	CHECK(ParseResponse("HTTP/1.1 200\r\nContent-Length: 0\r\n\r\n", 4096, response) == CResponseParser::STATE_COMPLETE);

	const std::string bad[] =
	{
		"",
		"SSH-2.0-OpenSSH\r\n\r\n",
		"HTTP/2 200\r\n\r\n",
		"HTTP/1.1 2x0 OK\r\n\r\n",
		"HTTP/1.1 200 OK\r\nContent-Length: 10\r\n\r\nshort",
		"HTTP/1.1 200 OK\r\nContent-Length: 4\r\nContent-Length: 5\r\n\r\nbodyx",
		"HTTP/1.1 200 OK\r\nContent-Length: -1\r\n\r\n",
		"HTTP/1.1 200 OK\r\nContent-Length: 99999999999999999999\r\n\r\n",
		"HTTP/1.1 200 OK\r\nContent-Length: 65537\r\n\r\n",
		"HTTP/1.1 200 OK\r\nTransfer-Encoding: gzip\r\n\r\n",
		"HTTP/1.1 200 OK\r\nno colon\r\n\r\n",
		"HTTP/1.1 200 OK\r\nBad Name: 1\r\n\r\n",
		"HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\nzz\r\n",
		"HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\nffffffffffffffff\r\n",
		"HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n10001\r\n",
		"HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n3\r\nabcX\r\n0\r\n\r\n",
		"HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n3\r\nabc\r\n",
		"HTTP/1.1 200 OK\r\nX-Big: " + std::string(MAX_HEADER_SIZE, 'a') + "\r\n\r\n",
		"HTTP/1.1 200 OK\r\nX-Endless: " + std::string(MAX_HEADER_SIZE * 2, 'a'),
		"HTTP/1.1 200 OK\r\n\r\n" + std::string(MAX_BODY_SIZE + 1, 'a'),
		"HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n1;" + std::string(MAX_HEADER_SIZE * 2, 'e'),
	};
	for(const auto& input : bad)
	{
		CHECK(ParseResponse(input, 4096, response) == CResponseParser::STATE_FAILED);
		CHECK(ParseResponse(input, 5, response) == CResponseParser::STATE_FAILED);
	}

	std::string manyChunks = "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n";
	for(unsigned int i = 0; i < 70; i++) manyChunks += "400\r\n" + std::string(1024, 'a') + "\r\n";
	CHECK(ParseResponse(manyChunks + "0\r\n\r\n", 4096, response) == CResponseParser::STATE_FAILED);

	std::string interimFlood;
	for(unsigned int i = 0; i < 20000; i++) interimFlood += "HTTP/1.1 100 Continue\r\n\r\n";
	CHECK(ParseResponse(interimFlood, 4096, response) == CResponseParser::STATE_FAILED);

	std::string largest = "HTTP/1.1 200 OK\r\nContent-Length: 65536\r\n\r\n" + std::string(MAX_BODY_SIZE, 'a');
	CHECK(ParseResponse(largest, 4096, response) == CResponseParser::STATE_COMPLETE);
	CHECK(response.body.size() == MAX_BODY_SIZE);
}

static void TestRequest()
{
	Url url;
	ParseUrl("https://host.test/api/v1/", url);
	std::string request = BuildRequest("POST", url, "/sessions", "{}");
	CHECK(request.find("POST /api/v1/sessions HTTP/1.1\r\nHost: host.test\r\n") == 0);
	CHECK(request.find("Content-Type: application/json\r\n") != std::string::npos);
	CHECK(request.find("Content-Length: 2\r\n") != std::string::npos);
	CHECK(request.find("Connection: close\r\n") != std::string::npos);
	CHECK(request.size() > 6 && request.compare(request.size() - 6, 6, "\r\n\r\n{}") == 0);

	ParseUrl("http://[::1]:8080/api/v1", url);
	request = BuildRequest("POST", url, "/accounts", "{}");
	CHECK(request.find("Host: [::1]:8080\r\n") != std::string::npos);
}

static void TestValidation()
{
	CHECK(CheckNewUsername("abc").empty() && CheckNewUsername(std::string(32, 'a')).empty());
	CHECK(CheckNewUsername("A-z_09").empty());
	CHECK(!CheckNewUsername("ab").empty() && !CheckNewUsername(std::string(33, 'a')).empty());
	CHECK(!CheckNewUsername("has space").empty() && !CheckNewUsername("dot.ted").empty() && !CheckNewUsername("\xC3\xA9t\xC3\xA9").empty());
	CHECK(CheckNewPassword("12345678").empty() && CheckNewPassword(std::string(128, 'p')).empty());
	CHECK(!CheckNewPassword("1234567").empty() && !CheckNewPassword(std::string(129, 'p')).empty());
	//Limits are in bytes, as on the server
	CHECK(CheckNewPassword("\xE2\x82\xAC\xE2\x82\xAC\xE2\x82\xAC").empty());

	//None of these may reach the network, so the status stays zero
	const std::string api = "http://127.0.0.1:1/api/v1";
	CHECK_RESULT(CreateAccount(api, "ab", "password1"), false, 0, "Username");
	CHECK_RESULT(CreateAccount(api, "abc", "short"), false, 0, "Password");
	CHECK_RESULT(Login(api, "", "password1"), false, 0, "username");
	CHECK_RESULT(Login(api, "abc", ""), false, 0, "password");
	CHECK_RESULT(Login(api, "abc", "pass\xFFword"), false, 0, "cannot be sent");
	CHECK_RESULT(Login("not a url", "abc", "password1"), false, 0, "not a valid");
	CHECK_RESULT(Login("http://bahamut.stegall.me/api/v1", "abc", "password1"), false, 0, "unencrypted HTTP");
	CHECK_RESULT(CreateAccount("http://192.168.1.10:8080/api/v1", "abc", "password1"), false, 0, "unencrypted HTTP");
	CHECK_RESULT(Login(api, "abc", "password1"), false, 0, "Could not connect");
	CHECK_RESULT(Login("https://host.invalid/api/v1", "abc", "password1"), false, 0, "Could not find");
}

static void TestInterpretation()
{
	const std::string good = std::string("{\"session_id\":\"") + GOOD_SESSION_ID +
		"\",\"username\":\"Canonical\",\"expires_at\":\"2030-01-01T00:00:00Z\"}";
	auto result = InterpretLogin(MakeResponse(200, good), "canonical");
	CHECK_RESULT(result, true, 200, "");
	CHECK(result.sessionId == GOOD_SESSION_ID && result.username == "Canonical" && result.error.empty());

	const std::string badIds[] =
	{
		std::string(GOOD_SESSION_ID).substr(1),
		std::string(GOOD_SESSION_ID) + "0",
		"0123456789ABCDEF0123456789abcdef0123456789abcdef01234567",
		"g123456789abcdef0123456789abcdef0123456789abcdef01234567",
		"",
	};
	for(const auto& id : badIds)
	{
		result = InterpretLogin(MakeResponse(200, "{\"session_id\":\"" + id + "\",\"username\":\"a\"}"), "abc");
		CHECK_RESULT(result, false, 200, "could not understand");
		CHECK(result.sessionId.empty());
	}
	CHECK_RESULT(InterpretLogin(MakeResponse(200, "<html>portal</html>"), "abc"), false, 200, "could not understand");
	CHECK_RESULT(InterpretLogin(MakeResponse(200, "{\"session_id\":42}"), "abc"), false, 200, "could not understand");

	result = InterpretCreateAccount(MakeResponse(201, "{\"username\":\"abc\",\"created_at\":\"x\"}"), "abc");
	CHECK_RESULT(result, true, 201, "");
	CHECK(result.sessionId.empty() && result.username == "abc");
	CHECK_RESULT(InterpretCreateAccount(MakeResponse(200, "{\"username\":\"abc\"}"), "abc"), false, 200, "Unexpected");
	CHECK_RESULT(InterpretCreateAccount(MakeResponse(201, "ok"), "abc"), false, 201, "could not understand");

	CHECK_RESULT(InterpretLogin(MakeResponse(400, Envelope("validation_error", "username is required and must be a string")), "a"),
		false, 400, "Username is required and must be a string.");
	CHECK_RESULT(InterpretLogin(MakeResponse(401, Envelope("invalid_credentials", "invalid credentials")), "a"),
		false, 401, "Incorrect username or password.");
	CHECK_RESULT(InterpretCreateAccount(MakeResponse(409, Envelope("username_taken", "username is already registered")), "a"),
		false, 409, "already registered");
	CHECK_RESULT(InterpretLogin(MakeResponse(429, Envelope("rate_limited", "too many login attempts from this address"), "45"), "a"),
		false, 429, "Too many login attempts from this address. Try again in 45 seconds.");
	CHECK_RESULT(InterpretLogin(MakeResponse(429, Envelope("rate_limited", "account temporarily locked due to failed login attempts"), "899"), "a"),
		false, 429, "Try again in 15 minutes.");
	CHECK_RESULT(InterpretLogin(MakeResponse(429, "", "1"), "a"), false, 429, "Try again in 1 second.");
	CHECK_RESULT(InterpretLogin(MakeResponse(429, ""), "a"), false, 429, "Please wait");
	CHECK_RESULT(InterpretLogin(MakeResponse(429, "", "Wed, 21 Oct 2015 07:28:00 GMT"), "a"), false, 429, "Please wait");
	CHECK_RESULT(InterpretCreateAccount(MakeResponse(500, Envelope("server_error", "account creation disabled")), "a"),
		false, 500, "Account creation is disabled");
	CHECK_RESULT(InterpretLogin(MakeResponse(500, Envelope("server_error", "internal error")), "a"), false, 500, "internal error");
	CHECK_RESULT(InterpretLogin(MakeResponse(503, ""), "a"), false, 503, "temporarily unavailable");
	CHECK_RESULT(InterpretLogin(MakeResponse(307, ""), "a"), false, 307, "redirect");
	CHECK_RESULT(InterpretLogin(MakeResponse(404, ""), "a"), false, 404, "No Bahamut login service");
	CHECK_RESULT(InterpretLogin(MakeResponse(418, ""), "a"), false, 418, "HTTP 418");

	result = InterpretLogin(MakeResponse(400, Envelope("validation_error", "bad\\u0000\\r\\nnews")), "a");
	CHECK(result.error == "Bad   news.");
	std::string longMessage(299, 'a');
	for(unsigned int i = 0; i < 100; i++) longMessage += "\xC3\xA9";
	result = InterpretLogin(MakeResponse(400, Envelope("validation_error", longMessage.c_str())), "a");
	CHECK(result.error.size() <= 301 && IsValidUtf8(result.error));
}

static int RunUnit()
{
	TestUrls();
	TestJson();
	TestResponseParser();
	TestRequest();
	TestValidation();
	TestInterpretation();
	return 0;
}

//Against mock_server.py. The trusted run has the mock CA in cacert.pem next to the binary.
static void RunMock(bool trusted)
{
	const std::string password = "p@ss \"word\"\\ \xC3\xA9\xF0\x9F\x98\x80";
	auto plain = [] (const char* scenario) { return std::string("http://127.0.0.1:18080/") + scenario + "/api/v1"; };
	auto tls = [] (int port) { return "https://localhost:" + std::to_string(port) + "/ok/api/v1"; };

	if(!trusted)
	{
		CHECK_RESULT(Login(tls(18443), "tester", password), false, 0, "not signed by a trusted authority");
		return;
	}

	auto result = Login(plain("ok"), "tester", password);
	CHECK_RESULT(result, true, 200, "");
	CHECK(result.sessionId == GOOD_SESSION_ID && result.username == "tester");
	CHECK_RESULT(CreateAccount(plain("ok"), "tester", password), true, 201, "");
	CHECK_RESULT(Login("http://localhost:18080/ok/api/v1/", "tester", password), true, 200, "");
	CHECK_RESULT(Login(plain("chunked"), "tester", password), true, 200, "");
	CHECK_RESULT(Login(plain("closedelim"), "tester", password), true, 200, "");
	CHECK_RESULT(Login(plain("redirect"), "tester", password), false, 307, "redirect");
	CHECK_RESULT(CreateAccount(plain("taken"), "tester", password), false, 409, "already registered");
	CHECK_RESULT(Login(plain("locked"), "tester", password), false, 429, "Try again in 15 minutes.");
	CHECK_RESULT(Login(plain("huge"), "tester", password), false, 0, "incomplete or invalid");
	CHECK_RESULT(Login(plain("hugechunk"), "tester", password), false, 0, "incomplete or invalid");
	CHECK_RESULT(Login(plain("truncated"), "tester", password), false, 0, "incomplete or invalid");
	CHECK_RESULT(Login(plain("garbage"), "tester", password), false, 0, "incomplete or invalid");

	time_t start = time(nullptr);
	CHECK_RESULT(Login(plain("hang"), "tester", password), false, 0, "Timed out waiting");
	double elapsed = difftime(time(nullptr), start);
	printf("hung server abandoned after %.0f seconds\n", elapsed);
	CHECK(elapsed >= 29 && elapsed <= 40);

	//TLS with the anchor from cacert.pem
	CHECK_RESULT(Login(tls(18443), "tester", password), true, 200, "");
	CHECK_RESULT(CreateAccount(tls(18443), "tester", password), true, 201, "");
	CHECK_RESULT(Login("https://localhost:18443/closedelim/api/v1", "tester", password), true, 200, "");
	CHECK_RESULT(Login("https://localhost:18443/abrupt/api/v1", "tester", password), false, 0, "incomplete or invalid");
	CHECK_RESULT(Login(tls(18444), "tester", password), false, 0, "date and time");
	CHECK_RESULT(Login(tls(18445), "tester", password), false, 0, "does not match the server name localhost");
	CHECK_RESULT(Login(tls(18446), "tester", password), false, 0, "Could not establish a secure connection");
	CHECK_RESULT(Login("https://127.0.0.1:18443/ok/api/v1", "tester", password), false, 0, "does not match");
}

//Run under faketime so the certificate is not valid yet.
static void RunClock()
{
	CHECK_RESULT(Login("https://localhost:18443/ok/api/v1", "tester", "password1"), false, 0, "date and time");
}

static std::string RawPost(const std::string& apiUrl, const char* resource, const std::string& body, int expectedStatus, int line)
{
	Url url;
	ParseUrl(apiUrl, url);
	HttpResponse response;
	std::string error;
	bool exchanged = Exchange(url, BuildRequest("POST", url, resource, body), TlsOptions(), response, error);
	Check(exchanged && response.status == expectedStatus, "raw post status", line);
	if(!exchanged || response.status != expectedStatus) printf("  got %d %s\n", response.status, error.c_str());
	return InterpretCreateAccount(response, std::string()).error;
}

static void Report(const char* label, const Result& result)
{
	printf("  %-28s ok=%d status=%d %s\n", label, result.ok ? 1 : 0, result.httpStatus, result.error.c_str());
}

//Expects a freshly started Bahamut auth server with default limits.
static void RunEndToEnd(const std::string& api)
{
	const std::string suffix = std::to_string(static_cast<unsigned long>(time(nullptr)) % 100000000UL);
	const std::string user = "e2e_" + suffix;
	const std::string other = "e2e-x_" + suffix;
	const std::string password = "correct horse battery";
	const std::string hardPassword = "q\"uo\\te /\t\xC3\xA9\xE2\x82\xAC\xF0\x9F\x98\x80";

	Result result;

	//Five registrations are allowed per address and hour
	Report("create", result = CreateAccount(api, user, password));
	CHECK_RESULT(result, true, 201, "");
	CHECK(result.username == user && result.sessionId.empty());
	Report("create duplicate", result = CreateAccount(api, user, password));
	CHECK_RESULT(result, false, 409, "already registered");
	auto message = RawPost(api, "/accounts", "{\"username\":\"ab\",\"password\":\"longenough1\"}", 400, __LINE__);
	printf("  %-28s %s\n", "server validation", message.c_str());
	CHECK(message == "Username must be at least 3 characters.");
	Report("create escaped password", result = CreateAccount(api, other, hardPassword));
	CHECK_RESULT(result, true, 201, "");
	message = RawPost(api, "/accounts", "[]", 400, __LINE__);
	printf("  %-28s %s\n", "server bad body", message.c_str());
	CHECK(message.find("JSON object") != std::string::npos);
	Report("create over limit", result = CreateAccount(api, "e2e_over_" + suffix, password));
	CHECK_RESULT(result, false, 429, "registration attempts");
	CHECK(result.error.find("Try again in") != std::string::npos);

	//Ten logins are allowed per address and minute, five failures lock a name
	Report("login", result = Login(api, user, password));
	CHECK_RESULT(result, true, 200, "");
	CHECK(result.sessionId.size() == 56 && result.username == user);
	Report("login escaped password", result = Login(api, other, hardPassword));
	CHECK_RESULT(result, true, 200, "");
	CHECK(result.sessionId.size() == 56);
	for(unsigned int i = 0; i < 5; i++)
	{
		result = Login(api, user, "wrong password");
		CHECK_RESULT(result, false, 401, "Incorrect username or password.");
	}
	Report("wrong password x5", result);
	Report("login while locked", result = Login(api, user, password));
	CHECK_RESULT(result, false, 429, "locked");
	CHECK(result.error.find("Try again in") != std::string::npos);
	Report("unknown user", result = Login(api, "nobody_" + suffix, password));
	CHECK_RESULT(result, false, 401, "Incorrect username or password.");
	message = RawPost(api, "/sessions", "{}", 400, __LINE__);
	printf("  %-28s %s\n", "server missing field", message.c_str());
	CHECK(message.find("Username is required") == 0);
	Report("login over address limit", result = Login(api, other, hardPassword));
	CHECK_RESULT(result, false, 429, "login attempts from this address");
}

//get <url> [--no-builtin] [--anchors file]
static int RunGet(const std::vector<std::string>& arguments)
{
	Url url;
	if(arguments.empty() || !ParseUrl(arguments[0], url))
	{
		printf("usage: get <url> [--no-builtin] [--anchors file]\n");
		return 2;
	}
	TlsOptions options;
	for(size_t i = 1; i < arguments.size(); i++)
	{
		if(arguments[i] == "--no-builtin")
		{
			options.useBuiltinAnchors = false;
		}
		else if(arguments[i] == "--anchors" && (i + 1) < arguments.size())
		{
			std::ifstream file(arguments[++i].c_str(), std::ios::binary);
			options.extraAnchorsPem.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
		}
	}
	HttpResponse response;
	std::string error;
	if(!Exchange(url, BuildRequest("GET", url, "", std::string()), options, response, error))
	{
		printf("%s\n", error.c_str());
		return 1;
	}
	printf("HTTP %d %s\n", response.status, response.body.c_str());
	return (response.status >= 200 && response.status < 300) ? 0 : 1;
}

int main(int argc, char** argv)
{
	std::string mode = (argc > 1) ? argv[1] : "unit";
	std::vector<std::string> arguments;
	for(int i = 2; i < argc; i++) arguments.push_back(argv[i]);

	if(mode == "unit") RunUnit();
	else if(mode == "mock-trusted") RunMock(true);
	else if(mode == "mock-untrusted") RunMock(false);
	else if(mode == "mock-clock") RunClock();
	else if(mode == "e2e" && arguments.size() == 1) RunEndToEnd(arguments[0]);
	else if(mode == "get") return RunGet(arguments);
	else
	{
		printf("usage: api_tests unit|mock-trusted|mock-untrusted|mock-clock|e2e <apiUrl>|get <url>\n");
		return 2;
	}

	printf("%s: %d checks, %d failures\n", mode.c_str(), g_checks, g_failures);
	return (g_failures == 0) ? 0 : 1;
}
