#include "ApiInternal.h"

using namespace BahamutApi::Internal;

static const unsigned int MAX_DEPTH = 32;

const JsonValue* JsonValue::Find(const char* name) const
{
	if(type != TYPE_OBJECT) return nullptr;
	auto member = members.find(name);
	return (member != members.end()) ? member->second.get() : nullptr;
}

const std::string* JsonValue::FindString(const char* name) const
{
	const JsonValue* value = Find(name);
	return (value != nullptr && value->type == TYPE_STRING) ? &value->string : nullptr;
}

bool BahamutApi::Internal::IsValidUtf8(const std::string& text)
{
	size_t size = text.size();
	size_t i = 0;
	while(i < size)
	{
		unsigned char lead = static_cast<unsigned char>(text[i]);
		if(lead < 0x80)
		{
			i++;
			continue;
		}

		size_t length = 0;
		unsigned long codePoint = 0;
		unsigned long minimum = 0;
		if((lead & 0xE0) == 0xC0)		{ length = 2; codePoint = lead & 0x1F; minimum = 0x80; }
		else if((lead & 0xF0) == 0xE0)	{ length = 3; codePoint = lead & 0x0F; minimum = 0x800; }
		else if((lead & 0xF8) == 0xF0)	{ length = 4; codePoint = lead & 0x07; minimum = 0x10000; }
		else return false;

		if(size - i < length) return false;
		for(size_t j = 1; j < length; j++)
		{
			unsigned char next = static_cast<unsigned char>(text[i + j]);
			if((next & 0xC0) != 0x80) return false;
			codePoint = (codePoint << 6) | (next & 0x3F);
		}
		if(codePoint < minimum || codePoint > 0x10FFFF) return false;
		if(codePoint >= 0xD800 && codePoint <= 0xDFFF) return false;
		i += length;
	}
	return true;
}

void BahamutApi::Internal::AppendJsonString(std::string& output, const std::string& value)
{
	static const char* HEX_DIGITS = "0123456789abcdef";
	output += '"';
	for(char c : value)
	{
		unsigned char byte = static_cast<unsigned char>(c);
		if(c == '"' || c == '\\')
		{
			output += '\\';
			output += c;
		}
		else if(byte < 0x20)
		{
			output += "\\u00";
			output += HEX_DIGITS[byte >> 4];
			output += HEX_DIGITS[byte & 0x0F];
		}
		else
		{
			output += c;
		}
	}
	output += '"';
}

namespace
{
	class CJsonParser
	{
	public:
		CJsonParser(const std::string& text)
		: m_text(text)
		{

		}

		bool Parse(JsonValue& value)
		{
			if(!ParseValue(value, 0)) return false;
			SkipSpace();
			return m_position == m_text.size();
		}

	private:
		void SkipSpace()
		{
			while(m_position < m_text.size())
			{
				char c = m_text[m_position];
				if(c != ' ' && c != '\t' && c != '\r' && c != '\n') break;
				m_position++;
			}
		}

		char Peek() const
		{
			return (m_position < m_text.size()) ? m_text[m_position] : 0;
		}

		bool Accept(char expected)
		{
			if(Peek() != expected) return false;
			m_position++;
			return true;
		}

		bool AcceptWord(const char* word)
		{
			for(; *word != 0; word++)
			{
				if(!Accept(*word)) return false;
			}
			return true;
		}

		bool ParseValue(JsonValue& value, unsigned int depth)
		{
			if(depth > MAX_DEPTH) return false;
			SkipSpace();
			switch(Peek())
			{
			case '{':
				return ParseObject(value, depth);
			case '[':
				return ParseArray(value, depth);
			case '"':
				value.type = JsonValue::TYPE_STRING;
				return ParseString(value.string);
			case 't':
				value.type = JsonValue::TYPE_BOOL;
				return AcceptWord("true");
			case 'f':
				value.type = JsonValue::TYPE_BOOL;
				return AcceptWord("false");
			case 'n':
				value.type = JsonValue::TYPE_NULL;
				return AcceptWord("null");
			default:
				value.type = JsonValue::TYPE_NUMBER;
				return ParseNumber();
			}
		}

		bool ParseObject(JsonValue& value, unsigned int depth)
		{
			value.type = JsonValue::TYPE_OBJECT;
			m_position++;
			SkipSpace();
			if(Accept('}')) return true;
			while(1)
			{
				SkipSpace();
				std::string name;
				if(Peek() != '"' || !ParseString(name)) return false;
				SkipSpace();
				if(!Accept(':')) return false;
				auto member = std::make_shared<JsonValue>();
				if(!ParseValue(*member, depth + 1)) return false;
				value.members[name] = member;
				SkipSpace();
				if(Accept('}')) return true;
				if(!Accept(',')) return false;
			}
		}

		bool ParseArray(JsonValue& value, unsigned int depth)
		{
			value.type = JsonValue::TYPE_ARRAY;
			m_position++;
			SkipSpace();
			if(Accept(']')) return true;
			while(1)
			{
				JsonValue element;
				if(!ParseValue(element, depth + 1)) return false;
				SkipSpace();
				if(Accept(']')) return true;
				if(!Accept(',')) return false;
			}
		}

		bool ParseDigits()
		{
			size_t start = m_position;
			while(Peek() >= '0' && Peek() <= '9') m_position++;
			return m_position != start;
		}

		bool ParseNumber()
		{
			Accept('-');
			if(!Accept('0') && !ParseDigits()) return false;
			if(Accept('.') && !ParseDigits()) return false;
			if(Accept('e') || Accept('E'))
			{
				if(!Accept('+')) Accept('-');
				if(!ParseDigits()) return false;
			}
			return true;
		}

		bool ParseHex4(unsigned long& result)
		{
			result = 0;
			for(unsigned int i = 0; i < 4; i++)
			{
				char c = Peek();
				unsigned long digit = 0;
				if(c >= '0' && c <= '9') digit = c - '0';
				else if(c >= 'a' && c <= 'f') digit = c - 'a' + 10;
				else if(c >= 'A' && c <= 'F') digit = c - 'A' + 10;
				else return false;
				result = (result << 4) | digit;
				m_position++;
			}
			return true;
		}

		bool ParseEscapedCodePoint(std::string& output)
		{
			unsigned long codePoint = 0;
			if(!ParseHex4(codePoint)) return false;
			if(codePoint >= 0xDC00 && codePoint <= 0xDFFF) return false;
			if(codePoint >= 0xD800 && codePoint <= 0xDBFF)
			{
				unsigned long low = 0;
				if(!Accept('\\') || !Accept('u') || !ParseHex4(low)) return false;
				if(low < 0xDC00 || low > 0xDFFF) return false;
				codePoint = 0x10000 + ((codePoint - 0xD800) << 10) + (low - 0xDC00);
			}
			if(codePoint < 0x80)
			{
				output += static_cast<char>(codePoint);
			}
			else if(codePoint < 0x800)
			{
				output += static_cast<char>(0xC0 | (codePoint >> 6));
				output += static_cast<char>(0x80 | (codePoint & 0x3F));
			}
			else if(codePoint < 0x10000)
			{
				output += static_cast<char>(0xE0 | (codePoint >> 12));
				output += static_cast<char>(0x80 | ((codePoint >> 6) & 0x3F));
				output += static_cast<char>(0x80 | (codePoint & 0x3F));
			}
			else
			{
				output += static_cast<char>(0xF0 | (codePoint >> 18));
				output += static_cast<char>(0x80 | ((codePoint >> 12) & 0x3F));
				output += static_cast<char>(0x80 | ((codePoint >> 6) & 0x3F));
				output += static_cast<char>(0x80 | (codePoint & 0x3F));
			}
			return true;
		}

		bool ParseString(std::string& output)
		{
			m_position++;
			while(m_position < m_text.size())
			{
				char c = m_text[m_position++];
				if(c == '"') return true;
				if(static_cast<unsigned char>(c) < 0x20) return false;
				if(c != '\\')
				{
					output += c;
					continue;
				}
				if(m_position >= m_text.size()) return false;
				switch(m_text[m_position++])
				{
				case '"':	output += '"'; break;
				case '\\':	output += '\\'; break;
				case '/':	output += '/'; break;
				case 'b':	output += '\b'; break;
				case 'f':	output += '\f'; break;
				case 'n':	output += '\n'; break;
				case 'r':	output += '\r'; break;
				case 't':	output += '\t'; break;
				case 'u':
					if(!ParseEscapedCodePoint(output)) return false;
					break;
				default:
					return false;
				}
			}
			return false;
		}

		const std::string&	m_text;
		size_t				m_position = 0;
	};
}

bool BahamutApi::Internal::ParseJson(const std::string& text, JsonValue& value)
{
	value = JsonValue();
	if(!IsValidUtf8(text)) return false;
	return CJsonParser(text).Parse(value);
}
