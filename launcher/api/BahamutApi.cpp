#include "ApiInternal.h"

using namespace BahamutApi;
using namespace BahamutApi::Internal;

static const size_t USERNAME_MIN_LENGTH		= 3;
static const size_t USERNAME_MAX_LENGTH		= 32;
static const size_t PASSWORD_MIN_BYTES		= 8;
static const size_t PASSWORD_MAX_BYTES		= 128;
static const size_t SESSION_ID_LENGTH		= 56;
static const size_t MESSAGE_MAX_BYTES		= 300;

void Internal::SecureWipe(void* data, size_t size)
{
	volatile unsigned char* bytes = static_cast<volatile unsigned char*>(data);
	for(size_t i = 0; i < size; i++)
	{
		bytes[i] = 0;
	}
}

void Internal::SecureWipe(std::string& value)
{
	if(!value.empty())
	{
		SecureWipe(&value[0], value.size());
	}
	value.clear();
}

std::string Internal::CheckNewUsername(const std::string& username)
{
	if(username.size() < USERNAME_MIN_LENGTH || username.size() > USERNAME_MAX_LENGTH)
	{
		return "Username must be 3 to 32 characters long.";
	}
	for(char c : username)
	{
		bool allowed =
			(c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
			(c == '_') || (c == '-');
		if(!allowed)
		{
			return "Username may only contain letters A-Z, digits, underscore and hyphen.";
		}
	}
	return std::string();
}

std::string Internal::CheckNewPassword(const std::string& password)
{
	if(password.size() < PASSWORD_MIN_BYTES)
	{
		return "Password must be at least 8 characters long.";
	}
	if(password.size() > PASSWORD_MAX_BYTES)
	{
		return "Password is too long: the limit is 128 bytes.";
	}
	return std::string();
}

static bool IsSessionId(const std::string& value)
{
	if(value.size() != SESSION_ID_LENGTH) return false;
	for(char c : value)
	{
		if(!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
	}
	return true;
}

//Turns a server supplied message into a sentence that is safe to show.
static std::string MakeSentence(const std::string& message)
{
	std::string result = message;
	for(char& c : result)
	{
		if((static_cast<unsigned char>(c) < 0x20) || (c == 0x7F)) c = ' ';
	}
	if(result.size() > MESSAGE_MAX_BYTES)
	{
		size_t end = MESSAGE_MAX_BYTES;
		while(end > 0 && (static_cast<unsigned char>(result[end]) & 0xC0) == 0x80) end--;
		result.resize(end);
	}
	while(!result.empty() && result.back() == ' ') result.resize(result.size() - 1);
	if(result.empty()) return result;
	if(result[0] >= 'a' && result[0] <= 'z') result[0] = static_cast<char>(result[0] - 'a' + 'A');
	char last = result.back();
	if(last != '.' && last != '!' && last != '?') result += '.';
	return result;
}

static std::string FormatWait(const HttpResponse& response)
{
	auto header = response.headers.find("retry-after");
	if(header == response.headers.end()) return "Please wait a while and try again.";
	const std::string& value = header->second;
	if(value.empty() || value.size() > 6 || value.find_first_not_of("0123456789") != std::string::npos)
	{
		return "Please wait a while and try again.";
	}
	unsigned long seconds = 0;
	for(char c : value) seconds = (seconds * 10) + (c - '0');
	if(seconds < 1) seconds = 1;
	if(seconds < 120)
	{
		return "Try again in " + std::to_string(seconds) + (seconds == 1 ? " second." : " seconds.");
	}
	return "Try again in " + std::to_string((seconds + 59) / 60) + " minutes.";
}

static Result MakeError(const std::string& message, int httpStatus = 0)
{
	Result result;
	result.error = message;
	result.httpStatus = httpStatus;
	return result;
}

static Result InterpretError(const HttpResponse& response)
{
	int status = response.status;

	std::string code;
	std::string message;
	{
		JsonValue document;
		if(ParseJson(response.body, document))
		{
			if(const JsonValue* error = document.Find("error"))
			{
				if(const std::string* value = error->FindString("code")) code = *value;
				if(const std::string* value = error->FindString("message")) message = *value;
			}
		}
	}

	std::string text;
	if(status == 400 && !message.empty())
	{
		text = MakeSentence(message);
	}
	else if(status == 401 && code == "invalid_credentials")
	{
		text = "Incorrect username or password.";
	}
	else if(status == 409)
	{
		text = "That username is already registered.";
	}
	else if(status == 429)
	{
		text = message.empty() ? std::string("Too many attempts.") : MakeSentence(message);
		text += " " + FormatWait(response);
	}
	else if(status == 500 && message == "account creation disabled")
	{
		text = "Account creation is disabled on this server.";
	}
	else if(status == 502 || status == 503 || status == 504)
	{
		text = "The server is temporarily unavailable. Please try again later.";
	}
	else if(status >= 500)
	{
		text = "The server reported an internal error. Please try again later.";
	}
	else if(status >= 300 && status < 400)
	{
		text = "The server tried to redirect the request, which is not allowed. Check the server address.";
	}
	else if(status == 404)
	{
		text = "No Bahamut login service was found at this server address.";
	}
	else
	{
		text = "Unexpected response from the server (HTTP " + std::to_string(status) + ").";
	}
	return MakeError(text, status);
}

static const char* UNREADABLE_RESPONSE = "The server sent a response the launcher could not understand.";

Result Internal::InterpretLogin(const HttpResponse& response, const std::string& username)
{
	if(response.status != 200) return InterpretError(response);

	JsonValue document;
	if(!ParseJson(response.body, document)) return MakeError(UNREADABLE_RESPONSE, response.status);

	const std::string* sessionId = document.FindString("session_id");
	if(sessionId == nullptr || !IsSessionId(*sessionId)) return MakeError(UNREADABLE_RESPONSE, response.status);

	Result result;
	result.ok = true;
	result.sessionId = *sessionId;
	result.username = username;
	const std::string* serverUsername = document.FindString("username");
	if(serverUsername != nullptr && CheckNewUsername(*serverUsername).empty())
	{
		result.username = *serverUsername;
	}
	result.httpStatus = response.status;
	return result;
}

Result Internal::InterpretCreateAccount(const HttpResponse& response, const std::string& username)
{
	if(response.status != 201) return InterpretError(response);

	JsonValue document;
	if(!ParseJson(response.body, document) || document.FindString("username") == nullptr)
	{
		return MakeError(UNREADABLE_RESPONSE, response.status);
	}

	Result result;
	result.ok = true;
	result.username = username;
	result.httpStatus = response.status;
	return result;
}

static Result Submit(const std::string& apiUrl, const char* resource, const std::string& username, const std::string& password, bool creating)
{
	Url url;
	if(!ParseUrl(apiUrl, url))
	{
		return MakeError("The login server address is not a valid http or https URL.");
	}
	if(!url.secure && !IsLoopbackHost(url.host))
	{
		return MakeError("Refusing to send a password over unencrypted HTTP to " + url.host + ". Use an https address.");
	}

	if(creating)
	{
		auto problem = CheckNewUsername(username);
		if(problem.empty()) problem = CheckNewPassword(password);
		if(!problem.empty()) return MakeError(problem);
	}
	else
	{
		if(username.empty()) return MakeError("Please enter your username.");
		if(password.empty()) return MakeError("Please enter your password.");
	}
	if(!IsValidUtf8(username) || !IsValidUtf8(password))
	{
		return MakeError("The username or password contains characters that cannot be sent.");
	}

	std::string body;
	//Reserved up front so no reallocation leaves a copy of the password behind
	body.reserve((username.size() + password.size()) * 6 + 64);
	body += "{\"username\":";
	AppendJsonString(body, username);
	body += ",\"password\":";
	AppendJsonString(body, password);
	body += "}";

	std::string request = BuildRequest("POST", url, resource, body);
	SecureWipe(body);

	HttpResponse response;
	std::string error;
	bool exchanged = Exchange(url, request, TlsOptions(), response, error);
	SecureWipe(request);
	if(!exchanged) return MakeError(error);

	auto result = creating ? InterpretCreateAccount(response, username) : InterpretLogin(response, username);
	SecureWipe(response.body);
	return result;
}

static Result GuardedSubmit(const std::string& apiUrl, const char* resource, const std::string& username, const std::string& password, bool creating)
{
	try
	{
		return Submit(apiUrl, resource, username, password, creating);
	}
	catch(...)
	{
		Result result;
		try
		{
			result.error = "The request failed unexpectedly.";
		}
		catch(...)
		{

		}
		return result;
	}
}

Result BahamutApi::Login(const std::string& apiUrl, const std::string& username, const std::string& password)
{
	return GuardedSubmit(apiUrl, "/sessions", username, password, false);
}

Result BahamutApi::CreateAccount(const std::string& apiUrl, const std::string& username, const std::string& password)
{
	return GuardedSubmit(apiUrl, "/accounts", username, password, true);
}
