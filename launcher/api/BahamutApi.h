#pragma once

#include <string>

namespace BahamutApi
{
	struct Result
	{
		bool			ok = false;
		std::string		sessionId;
		std::string		username;
		std::string		error;
		int				httpStatus = 0;
	};

	//apiUrl is like "https://host[:port]/api/v1". Strings are UTF-8. Both calls block and never throw.
	Result				Login(const std::string& apiUrl, const std::string& username, const std::string& password);

	//Does not log in: ok is true with an empty sessionId.
	Result				CreateAccount(const std::string& apiUrl, const std::string& username, const std::string& password);
}
