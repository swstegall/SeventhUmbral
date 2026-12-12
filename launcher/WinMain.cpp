#include <commctrl.h>
#include "Utf8.h"
#include "LauncherWindow.h"
#include "AppDef.h"
#include "AppPreferences.h"
#include "AppConfig.h"
#include "Utils.h"
#include "string_format.h"
#include "PatchProcess.h"
#include "../common/GameInstallInfo.h"

void PrepareGameLocation()
{
	CAppConfig::GetInstance().RegisterPreferenceString(PREF_LAUNCHER_GAME_LOCATION, "");

	auto currentGameLocation = Framework::Utf8::ConvertFrom(CAppConfig::GetInstance().GetPreferenceString(PREF_LAUNCHER_GAME_LOCATION));

	//Already setup, don't go any further
	if(!currentGameLocation.empty()) return;

	auto detectedGameLocation = CGameInstallInfo::GetInstallPath();
	if(!detectedGameLocation.empty())
	{
		std::tstring message = string_format(
			_T("The launcher has detected a Final Fantasy XIV installation at this location:\r\n\r\n")
			_T("%s\r\n\r\n")
			_T("Do you want the launcher to use that game location?\r\n\r\n")
			_T("(Selecting \"No\" will ask you for a different game location. You will also be able to change that setting later in the launcher.)"),
			detectedGameLocation.c_str());
		if(MessageBox(NULL, message.c_str(), APP_NAME, MB_YESNO | MB_ICONINFORMATION) == IDYES)
		{
			CAppConfig::GetInstance().SetPreferenceString(PREF_LAUNCHER_GAME_LOCATION, Framework::Utf8::ConvertTo(detectedGameLocation).c_str());
			return;
		}
	}
	else
	{
		const TCHAR* message =
			_T("The launcher couldn't detect a Final Fantasy XIV installation. Do you want to select a game location now?\r\n\r\n")
			_T("(You will also be able to change that setting later in the launcher.)");
		if(MessageBox(NULL, message, APP_NAME, MB_YESNO | MB_ICONINFORMATION) == IDNO)
		{
			return;
		}
	}

	//If we get here, then, the user wants to select a new game location
	auto newLocation = Utils::BrowseForGameLocation(NULL);
	if(!newLocation.empty())
	{
		CAppConfig::GetInstance().SetPreferenceString(PREF_LAUNCHER_GAME_LOCATION, Framework::Utf8::ConvertTo(newLocation).c_str());
	}
}

int WINAPI _tWinMain(HINSTANCE, HINSTANCE, LPTSTR commandLine, int)
{
	CoInitialize(NULL);

	//XP only draws a manifested (comctl32 v6) dialog once the library has registered its classes
	INITCOMMONCONTROLSEX commonControls = {};
	commonControls.dwSize = sizeof(commonControls);
	commonControls.dwICC = ICC_STANDARD_CLASSES | ICC_PROGRESS_CLASS;
	InitCommonControlsEx(&commonControls);

	WSADATA wsaData;
	if(WSAStartup(MAKEWORD(2, 2), &wsaData) != 0)
	{
		MessageBox(NULL, _T("Failed to initialize WinSock."), NULL, MB_ICONERROR);
		return -1;
	}

	PrepareGameLocation();
	
	if(!_tcscmp(commandLine, PARAMETER_UPDATE_GAME))
	{
		CPatchProcess::PatchGame();
	}
	else
	{
		CPatchProcess::CheckGameVersionAndStartUpdate();
	}

	{
		CLauncherWindow launcherWindow;
		launcherWindow.DoModal();
	}

	WSACleanup();
	return 0;
}
