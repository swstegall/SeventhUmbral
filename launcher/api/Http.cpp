#include "ApiInternal.h"

using namespace BahamutApi::Internal;

static char ToLower(char c)
{
	return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
}

static std::string ToLower(const std::string& text)
{
	std::string result = text;
	for(char& c : result) c = ToLower(c);
	return result;
}

static std::string Trim(const std::string& text)
{
	size_t start = text.find_first_not_of(" \t");
	if(start == std::string::npos) return std::string();
	size_t end = text.find_last_not_of(" \t");
	return text.substr(start, end - start + 1);
}

bool BahamutApi::Internal::ParseUrl(const std::string& text, Url& url)
{
	url = Url();

	//No spaces, control or non ASCII bytes: the parts are copied into request headers
	for(char c : text)
	{
		unsigned char byte = static_cast<unsigned char>(c);
		if(byte <= 0x20 || byte >= 0x7F) return false;
	}

	size_t schemeEnd = text.find("://");
	if(schemeEnd == std::string::npos) return false;
	std::string scheme = ToLower(text.substr(0, schemeEnd));
	if(scheme == "https") url.secure = true;
	else if(scheme != "http") return false;

	size_t authorityStart = schemeEnd + 3;
	size_t pathStart = text.find('/', authorityStart);
	if(pathStart == std::string::npos) pathStart = text.size();

	std::string authority = text.substr(authorityStart, pathStart - authorityStart);
	std::string port;
	bool hasPort = false;
	if(!authority.empty() && authority[0] == '[')
	{
		size_t close = authority.find(']');
		if(close == std::string::npos) return false;
		url.host = authority.substr(1, close - 1);
		if(url.host.find_first_not_of("0123456789abcdefABCDEF:.") != std::string::npos) return false;
		std::string rest = authority.substr(close + 1);
		if(!rest.empty())
		{
			if(rest[0] != ':') return false;
			port = rest.substr(1);
			hasPort = true;
		}
	}
	else
	{
		size_t colon = authority.find(':');
		if(colon != std::string::npos)
		{
			port = authority.substr(colon + 1);
			hasPort = true;
		}
		url.host = authority.substr(0, colon);
		if(url.host.find_first_not_of("0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ.-_") != std::string::npos) return false;
	}
	if(url.host.empty() || url.host.size() > 253) return false;

	url.port = url.secure ? 443 : 80;
	if(hasPort)
	{
		if(port.empty() || port.size() > 5 || port.find_first_not_of("0123456789") != std::string::npos) return false;
		unsigned long value = 0;
		for(char c : port) value = (value * 10) + (c - '0');
		if(value < 1 || value > 65535) return false;
		url.port = static_cast<unsigned int>(value);
	}

	url.path = text.substr(pathStart);
	if(url.path.find_first_of("?#\\") != std::string::npos) return false;
	while(!url.path.empty() && url.path.back() == '/') url.path.resize(url.path.size() - 1);

	return true;
}

bool BahamutApi::Internal::IsLoopbackHost(const std::string& host)
{
	return (host == "127.0.0.1") || (ToLower(host) == "localhost") || (host == "::1");
}

std::string BahamutApi::Internal::BuildRequest(const char* method, const Url& url, const char* resource, const std::string& body)
{
	std::string path = url.path + resource;
	if(path.empty()) path = "/";

	std::string host = (url.host.find(':') != std::string::npos) ? ("[" + url.host + "]") : url.host;
	if(url.port != (url.secure ? 443u : 80u)) host += ":" + std::to_string(url.port);

	std::string request;
	request.reserve(path.size() + host.size() + body.size() + 256);
	request += method;
	request += " " + path + " HTTP/1.1\r\n";
	request += "Host: " + host + "\r\n";
	request += "User-Agent: SeventhUmbralLauncher\r\n";
	request += "Accept: application/json\r\n";
	request += "Connection: close\r\n";
	if(!body.empty())
	{
		request += "Content-Type: application/json\r\n";
		request += "Content-Length: " + std::to_string(body.size()) + "\r\n";
	}
	request += "\r\n";
	request += body;
	return request;
}

CResponseParser::~CResponseParser()
{
	//A login response carries the session id
	SecureWipe(m_data);
	SecureWipe(m_response.body);
}

const HttpResponse& CResponseParser::GetResponse() const
{
	return m_response;
}

bool CResponseParser::Fail()
{
	m_phase = PHASE_ERROR;
	return false;
}

CResponseParser::STATE CResponseParser::Feed(const char* data, size_t size)
{
	if(m_phase != PHASE_DONE && m_phase != PHASE_ERROR)
	{
		if(size > MAX_RESPONSE_SIZE - m_total)
		{
			Fail();
		}
		else
		{
			m_total += size;
			m_data.append(data, size);
			while(Step())
			{

			}
		}
	}

	if(m_phase == PHASE_ERROR) return STATE_FAILED;
	return (m_phase == PHASE_DONE) ? STATE_COMPLETE : STATE_NEED_MORE;
}

CResponseParser::STATE CResponseParser::Finish(bool cleanClose)
{
	//Without a length, only an orderly close proves the body is whole
	if(m_phase == PHASE_CLOSE_BODY && cleanClose) m_phase = PHASE_DONE;
	return (m_phase == PHASE_DONE) ? STATE_COMPLETE : STATE_FAILED;
}

bool CResponseParser::ReadLine(std::string& line)
{
	size_t end = m_data.find("\r\n", m_position);
	if(end == std::string::npos)
	{
		if(m_data.size() - m_position > MAX_HEADER_SIZE) Fail();
		return false;
	}
	line = m_data.substr(m_position, end - m_position);
	m_position = end + 2;
	return true;
}

bool CResponseParser::ReadHeaders()
{
	size_t end = m_data.find("\r\n\r\n", m_position);
	if(end == std::string::npos)
	{
		if(m_data.size() > MAX_HEADER_SIZE) Fail();
		return false;
	}
	if(end + 4 > MAX_HEADER_SIZE) return Fail();

	std::string line;
	if(!ReadLine(line)) return Fail();
	if(line.size() < 12 || line.compare(0, 7, "HTTP/1.") != 0 || (line[7] != '0' && line[7] != '1') || line[8] != ' ') return Fail();
	if(line.size() > 12 && line[12] != ' ') return Fail();
	int status = 0;
	for(unsigned int i = 9; i < 12; i++)
	{
		if(line[i] < '0' || line[i] > '9') return Fail();
		status = (status * 10) + (line[i] - '0');
	}
	if(status < 100) return Fail();

	m_response.status = status;
	m_response.headers.clear();

	bool chunked = false;
	bool hasLength = false;
	size_t length = 0;
	while(1)
	{
		if(!ReadLine(line)) return Fail();
		if(line.empty()) break;
		size_t colon = line.find(':');
		if(colon == std::string::npos || colon == 0) return Fail();
		std::string name = ToLower(line.substr(0, colon));
		if(name.find_first_of(" \t") != std::string::npos) return Fail();
		std::string value = Trim(line.substr(colon + 1));
		if(name == "transfer-encoding")
		{
			if(ToLower(value) != "chunked" || chunked) return Fail();
			chunked = true;
		}
		else if(name == "content-length")
		{
			if(value.empty() || value.find_first_not_of("0123456789") != std::string::npos) return Fail();
			size_t parsed = 0;
			for(char c : value)
			{
				parsed = (parsed * 10) + (c - '0');
				if(parsed > MAX_BODY_SIZE) return Fail();
			}
			if(hasLength && parsed != length) return Fail();
			hasLength = true;
			length = parsed;
		}
		m_response.headers[name] = value;
	}

	if(status < 200)
	{
		//Interim response: the real one follows
		return true;
	}
	if(status == 204 || status == 304)
	{
		m_phase = PHASE_DONE;
	}
	else if(chunked)
	{
		m_phase = PHASE_CHUNK_SIZE;
	}
	else if(hasLength)
	{
		m_remaining = length;
		m_phase = PHASE_LENGTH_BODY;
	}
	else
	{
		m_phase = PHASE_CLOSE_BODY;
	}
	return true;
}

//Returns true while further progress is possible with the buffered bytes.
bool CResponseParser::Step()
{
	switch(m_phase)
	{
	case PHASE_HEADERS:
		return ReadHeaders();

	case PHASE_LENGTH_BODY:
	case PHASE_CHUNK_DATA:
		{
			size_t available = m_data.size() - m_position;
			size_t amount = (available < m_remaining) ? available : m_remaining;
			m_response.body.append(m_data, m_position, amount);
			m_position += amount;
			m_remaining -= amount;
			if(m_remaining != 0) return false;
			m_phase = (m_phase == PHASE_LENGTH_BODY) ? PHASE_DONE : PHASE_CHUNK_END;
			return true;
		}

	case PHASE_CLOSE_BODY:
		if(m_data.size() - m_position > MAX_BODY_SIZE - m_response.body.size()) return Fail();
		m_response.body.append(m_data, m_position, std::string::npos);
		m_position = m_data.size();
		return false;

	case PHASE_CHUNK_SIZE:
		{
			std::string line;
			if(!ReadLine(line)) return false;
			line = Trim(line.substr(0, line.find(';')));
			if(line.empty()) return Fail();
			size_t size = 0;
			for(char c : line)
			{
				char lower = ToLower(c);
				size_t digit = 0;
				if(lower >= '0' && lower <= '9') digit = lower - '0';
				else if(lower >= 'a' && lower <= 'f') digit = lower - 'a' + 10;
				else return Fail();
				size = (size * 16) + digit;
				if(size > MAX_BODY_SIZE) return Fail();
			}
			if(size > MAX_BODY_SIZE - m_response.body.size()) return Fail();
			m_remaining = size;
			m_phase = (size == 0) ? PHASE_TRAILERS : PHASE_CHUNK_DATA;
			return true;
		}

	case PHASE_CHUNK_END:
		if(m_data.size() - m_position < 2) return false;
		if(m_data.compare(m_position, 2, "\r\n") != 0) return Fail();
		m_position += 2;
		m_phase = PHASE_CHUNK_SIZE;
		return true;

	case PHASE_TRAILERS:
		{
			std::string line;
			if(!ReadLine(line)) return false;
			if(line.empty()) m_phase = PHASE_DONE;
			return true;
		}

	default:
		return false;
	}
}
