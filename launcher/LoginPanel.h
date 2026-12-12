#pragma once

#include <atomic>
#include <memory>
#include <string>
#include "api/BahamutApi.h"

//Posted to the dialog when a worker thread has finished a request
#define WM_LOGINPANEL_COMPLETE		(WM_APP + 1)

//Native log in and account creation controls, for servers that have an ApiUrl.
class CLoginPanel
{
public:
	void							Initialize(HWND);

	void							Show(const std::string&, const std::string&);
	void							Hide();
	bool							IsShown() const;
	const std::string&				GetServerName() const;
	bool							IsErrorStatus(HWND) const;

	void							SetInitialFocus();
	void							OnCommand(unsigned short);
	//True when a session was obtained. The panel stays busy until OnLaunchFailed.
	bool							OnRequestComplete(std::string&);
	void							OnLaunchFailed();

private:
	struct REQUEST
	{
		std::string					apiUrl;
		std::string					username;
		std::string					password;
		bool						createAccount = false;
		bool						afterCreate = false;
		BahamutApi::Result			result;
		std::atomic<bool>			done = { false };
	};

	bool							IsBusy() const;
	void							Submit(bool, bool = false);
	void							SetCreateMode(bool);
	void							SetStatus(const std::string&, bool = false);
	void							SetInputFocus(HWND);
	void							ClearPasswords();
	void							Update();

	HWND							m_dialog = NULL;
	HWND							m_titleLabel = NULL;
	HWND							m_usernameLabel = NULL;
	HWND							m_usernameEdit = NULL;
	HWND							m_passwordLabel = NULL;
	HWND							m_passwordEdit = NULL;
	HWND							m_confirmLabel = NULL;
	HWND							m_confirmEdit = NULL;
	HWND							m_loginButton = NULL;
	HWND							m_createButton = NULL;
	HWND							m_statusLabel = NULL;

	std::string						m_serverName;
	std::string						m_apiUrl;
	//Shared with the worker thread. Dropping it abandons the request and its result.
	std::shared_ptr<REQUEST>		m_request;
	bool							m_shown = false;
	bool							m_createMode = false;
	bool							m_launching = false;
	bool							m_statusIsError = false;
};
