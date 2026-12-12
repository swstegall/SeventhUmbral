#include "ServerDefs.h"
#include "xml/Parser.h"
#include "xml/FilteringNodeIterator.h"
#include "xml/Utils.h"
#include <memory>

CServerDefs::CServerDefs()
{

}

CServerDefs::~CServerDefs()
{

}

const CServerDefs::ServerMap& CServerDefs::GetServers() const
{
	return m_servers;
}

void CServerDefs::Read(Framework::CStream& inputStream)
{
	m_servers.clear();
	auto documentNode = std::unique_ptr<Framework::Xml::CNode>(Framework::Xml::CParser::ParseDocument(inputStream));
	if(!documentNode) return;
	for(const auto& serverNode : documentNode->SelectNodes("Servers/Server"))
	{
		//These forms leave the value alone when the attribute is missing; the returning forms throw
		std::string name;
		SERVER server;
		if(!Framework::Xml::GetAttributeStringValue(serverNode, "Name", &name)) continue;
		if(!Framework::Xml::GetAttributeStringValue(serverNode, "Address", &server.address)) continue;
		Framework::Xml::GetAttributeStringValue(serverNode, "LoginUrl", &server.loginUrl);
		Framework::Xml::GetAttributeStringValue(serverNode, "ApiUrl", &server.apiUrl);
		Framework::Xml::GetAttributeBoolValue(serverNode, "Default", &server.isDefault);
		m_servers.insert(std::make_pair(name, server));
	}
}
