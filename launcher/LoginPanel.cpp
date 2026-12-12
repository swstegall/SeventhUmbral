#include <thread>
#include "LoginPanel.h"
#include "resource.h"
#include "AppConfig.h"
#include "AppPreferences.h"

#define USERNAME_TEXT_LIMIT		32
//Above the server's 128 byte limit, so that too long a password is reported rather than cut
#define PASSWORD_TEXT_LIMIT		256

static std::wstring FromUtf8(const std::string& input)
{
	if(input.empty()) return std::wstring();
	int size = MultiByteToWideChar(CP_UTF8, 0, input.data(), input.size(), NULL, 0);
	std::wstring result(size, 0);
	MultiByteToWideChar(CP_UTF8, 0, input.data(), input.size(), &result[0], size);
	return result;
}

static void Wipe(std::string& value)
{
	if(!value.empty())
	{
		SecureZeroMemory(&value[0], value.size());
	}
	value.clear();
}

static std::string GetUtf8Text(HWND control)
{
	std::vector<wchar_t> buffer(GetWindowTextLengthW(control) + 1);
	int length = GetWindowTextW(control, buffer.data(), buffer.size());
	std::string result;
	if(length > 0)
	{
		int size = WideCharToMultiByte(CP_UTF8, 0, buffer.data(), length, NULL, 0, NULL, NULL);
		result.resize(size);
		WideCharToMultiByte(CP_UTF8, 0, buffer.data(), length, &result[0], size, NULL, NULL);
	}
	SecureZeroMemory(buffer.data(), buffer.size() * sizeof(wchar_t));
	return result;
}

void CLoginPanel::Initialize(HWND dialog)
{
	CAppConfig::GetInstance().RegisterPreferenceString(PREF_LAUNCHER_USERNAME, "");

	m_dialog			= dialog;
	m_titleLabel		= GetDlgItem(dialog, IDC_LOGINTITLE_LABEL);
	m_usernameLabel		= GetDlgItem(dialog, IDC_USERNAME_LABEL);
	m_usernameEdit		= GetDlgItem(dialog, IDC_USERNAME_EDIT);
	m_passwordLabel		= GetDlgItem(dialog, IDC_PASSWORD_LABEL);
	m_passwordEdit		= GetDlgItem(dialog, IDC_PASSWORD_EDIT);
	m_confirmLabel		= GetDlgItem(dialog, IDC_CONFIRMPASSWORD_LABEL);
	m_confirmEdit		= GetDlgItem(dialog, IDC_CONFIRMPASSWORD_EDIT);
	m_loginButton		= GetDlgItem(dialog, IDC_LOGIN_BUTTON);
	m_createButton		= GetDlgItem(dialog, IDC_CREATEACCOUNT_BUTTON);
	m_statusLabel		= GetDlgItem(dialog, IDC_LOGINSTATUS_LABEL);

	SendMessage(m_usernameEdit, EM_LIMITTEXT, USERNAME_TEXT_LIMIT, 0);
	SendMessage(m_passwordEdit, EM_LIMITTEXT, PASSWORD_TEXT_LIMIT, 0);
	SendMessage(m_confirmEdit, EM_LIMITTEXT, PASSWORD_TEXT_LIMIT, 0);

	Update();
}

void CLoginPanel::Show(const std::string& serverName, const std::string& apiUrl)
{
	if(m_shown && (serverName == m_serverName)) return;

	m_request.reset();
	m_launching = false;
	m_createMode = false;
	m_shown = true;
	m_serverName = serverName;
	m_apiUrl = apiUrl;

	ClearPasswords();
	if(GetWindowTextLength(m_usernameEdit) == 0)
	{
		auto username = CAppConfig::GetInstance().GetPreferenceString(PREF_LAUNCHER_USERNAME);
		SetWindowTextW(m_usernameEdit, FromUtf8(username).c_str());
	}
	SetStatus("");
	Update();
}

void CLoginPanel::Hide()
{
	if(!m_shown) return;

	m_request.reset();
	m_launching = false;
	m_createMode = false;
	m_shown = false;

	ClearPasswords();
	Update();
}

bool CLoginPanel::IsShown() const
{
	return m_shown;
}

const std::string& CLoginPanel::GetServerName() const
{
	return m_serverName;
}

bool CLoginPanel::IsErrorStatus(HWND window) const
{
	return (window == m_statusLabel) && m_statusIsError;
}

void CLoginPanel::SetInitialFocus()
{
	if(!m_shown || IsBusy()) return;
	SetInputFocus((GetWindowTextLength(m_usernameEdit) == 0) ? m_usernameEdit : m_passwordEdit);
}

void CLoginPanel::OnCommand(unsigned short cmdId)
{
	if(!m_shown || IsBusy()) return;

	if(cmdId == IDC_LOGIN_BUTTON)
	{
		//This button reads "Back" while creating an account
		if(m_createMode)
		{
			SetCreateMode(false);
		}
		else
		{
			Submit(false);
		}
	}
	else if(cmdId == IDC_CREATEACCOUNT_BUTTON)
	{
		if(m_createMode)
		{
			Submit(true);
		}
		else
		{
			SetCreateMode(true);
		}
	}
}

bool CLoginPanel::OnRequestComplete(std::string& sessionId)
{
	//An abandoned request is no longer referenced, so its message finds nothing to do
	if(!m_request || !m_request->done) return false;

	auto request = std::move(m_request);
	const auto& result = request->result;

	if(result.ok)
	{
		CAppConfig::GetInstance().SetPreferenceString(PREF_LAUNCHER_USERNAME, result.username.c_str());
	}

	if(request->createAccount && result.ok)
	{
		m_createMode = false;
		SetWindowText(m_confirmEdit, _T(""));
		Submit(false, true);
		return false;
	}

	if(!result.ok)
	{
		auto message = request->afterCreate ? ("Account created, but logging in failed. " + result.error) : result.error;
		SetStatus(message, true);
		Update();
		//409 is "username taken"
		SetInputFocus((result.httpStatus == 409) ? m_usernameEdit : m_passwordEdit);
		return false;
	}

	m_launching = true;
	SetStatus("Logged in. Starting the game...");
	Update();
	UpdateWindow(m_dialog);

	sessionId = result.sessionId;
	return true;
}

void CLoginPanel::OnLaunchFailed()
{
	m_launching = false;
	SetStatus("Logged in, but the game could not be started.", true);
	Update();
	SetInputFocus(m_loginButton);
}

bool CLoginPanel::IsBusy() const
{
	return m_request || m_launching;
}

void CLoginPanel::Submit(bool createAccount, bool afterCreate)
{
	auto request = std::make_shared<REQUEST>();
	request->apiUrl = m_apiUrl;
	request->createAccount = createAccount;
	request->afterCreate = afterCreate;
	request->username = GetUtf8Text(m_usernameEdit);
	request->password = GetUtf8Text(m_passwordEdit);

	if(request->username.empty())
	{
		Wipe(request->password);
		SetStatus("Please enter your username.", true);
		SetInputFocus(m_usernameEdit);
		return;
	}
	if(request->password.empty())
	{
		SetStatus("Please enter your password.", true);
		SetInputFocus(m_passwordEdit);
		return;
	}
	if(createAccount)
	{
		auto confirmation = GetUtf8Text(m_confirmEdit);
		bool matches = (confirmation == request->password);
		Wipe(confirmation);
		if(!matches)
		{
			Wipe(request->password);
			SetStatus("The passwords do not match.", true);
			SetInputFocus(m_confirmEdit);
			return;
		}
	}

	m_request = request;
	SetStatus(createAccount ? "Creating account..." : (afterCreate ? "Account created. Logging in..." : "Logging in..."));
	Update();

	try
	{
		//The thread touches only the request and posts to the window, so it may outlive both
		auto window = m_dialog;
		std::thread(
			[request, window] ()
			{
				request->result = request->createAccount ?
					BahamutApi::CreateAccount(request->apiUrl, request->username, request->password) :
					BahamutApi::Login(request->apiUrl, request->username, request->password);
				Wipe(request->password);
				request->done = true;
				PostMessage(window, WM_LOGINPANEL_COMPLETE, 0, 0);
			}
		).detach();
	}
	catch(const std::exception&)
	{
		m_request.reset();
		SetStatus("Could not start the request.", true);
		Update();
	}
}

void CLoginPanel::SetCreateMode(bool createMode)
{
	m_createMode = createMode;
	SetWindowText(m_confirmEdit, _T(""));
	SetStatus("");
	Update();

	if(GetWindowTextLength(m_usernameEdit) == 0)
	{
		SetInputFocus(m_usernameEdit);
	}
	else if(createMode && (GetWindowTextLength(m_passwordEdit) != 0))
	{
		SetInputFocus(m_confirmEdit);
	}
	else
	{
		SetInputFocus(m_passwordEdit);
	}
}

void CLoginPanel::SetStatus(const std::string& status, bool isError)
{
	m_statusIsError = isError;
	SetWindowTextW(m_statusLabel, FromUtf8(status).c_str());
}

void CLoginPanel::SetInputFocus(HWND control)
{
	//Leave the server list alone while the user is browsing it
	if(SendDlgItemMessage(m_dialog, IDC_SERVERADDRESS_COMBOBOX, CB_GETDROPPEDSTATE, 0, 0)) return;
	//Unlike SetFocus, this also moves the default button highlight and selects edit text
	SendMessage(m_dialog, WM_NEXTDLGCTL, reinterpret_cast<WPARAM>(control), TRUE);
}

void CLoginPanel::ClearPasswords()
{
	SetWindowText(m_passwordEdit, _T(""));
	SetWindowText(m_confirmEdit, _T(""));
}

void CLoginPanel::Update()
{
	bool busy = IsBusy();
	auto settingsButton = GetDlgItem(m_dialog, IDC_GAMESETTINGS_BUTTON);
	const HWND inputs[] = { m_usernameEdit, m_passwordEdit, m_confirmEdit, m_loginButton, m_createButton };

	//A disabled window that keeps the focus swallows the keyboard, so park the focus first
	if(m_shown && busy)
	{
		auto focus = GetFocus();
		bool focusAffected = (focus == settingsButton);
		for(auto input : inputs)
		{
			focusAffected |= (focus == input);
		}
		if(focusAffected)
		{
			//A label ignores input. The server list would let a stray key or wheel turn drop the request,
			//and focusing the dialog itself only hands the focus on to one of its controls.
			SendMessage(m_dialog, WM_NEXTDLGCTL, reinterpret_cast<WPARAM>(m_statusLabel), TRUE);
		}
	}

	auto title = (m_createMode ? "Create an account on " : "Log in to ") + m_serverName;
	SetWindowTextW(m_titleLabel, FromUtf8(title).c_str());
	SetWindowText(m_loginButton, m_createMode ? _T("Back") : _T("Log In"));

	const HWND controls[] = { m_titleLabel, m_usernameLabel, m_usernameEdit, m_passwordLabel, m_passwordEdit, m_loginButton, m_createButton, m_statusLabel };
	for(auto control : controls)
	{
		ShowWindow(control, m_shown ? SW_SHOW : SW_HIDE);
	}
	ShowWindow(m_confirmLabel, (m_shown && m_createMode) ? SW_SHOW : SW_HIDE);
	ShowWindow(m_confirmEdit, (m_shown && m_createMode) ? SW_SHOW : SW_HIDE);

	//A disabled default button also makes Enter do nothing
	for(auto input : inputs)
	{
		EnableWindow(input, m_shown && !busy);
	}
	EnableWindow(settingsButton, !(m_shown && busy));

	SendMessage(m_dialog, DM_SETDEFID, m_createMode ? IDC_CREATEACCOUNT_BUTTON : IDC_LOGIN_BUTTON, 0);
}
