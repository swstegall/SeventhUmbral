#include "PatchProcess.h"
#include "PathUtils.h"
#include "PatcherWindow.h"
#include "string_format.h"
#include "Utils.h"
#include "StdStreamUtils.h"
#include "AppDef.h"
#include "AppConfig.h"

void CPatchProcess::PatchGame()
{
	auto patchDownloadLocationPath = Framework::PathUtils::GetPersonalDataPath() / "ffxiv_patches";

	{
		std::tstring message = string_format(
			_T("The launcher needs to download 5.89GB of data to update the game. The files will be stored at this location:\r\n\r\n")
			_T("%s\r\n\r\n")
			_T("Do you want to continue?\r\n\r\n")
			_T("Yes: continue with this location\r\n")
			_T("No: choose a different location\r\n")
			_T("Cancel: do not update"),
			patchDownloadLocationPath.c_str());
		int pressedButton = MessageBox(NULL, message.c_str(), APP_NAME, MB_YESNOCANCEL | MB_ICONINFORMATION);
		if(pressedButton == IDCANCEL)
		{
			return;
		}
		if(pressedButton == IDNO)
		{
			auto newLocation = Utils::BrowseForFolder(NULL, _T("Specify patch download location."));
			if(newLocation.empty())
			{
				return;
			}
			patchDownloadLocationPath = newLocation;
		}
	}

	auto gameLocationPath = Utils::GetGameLocationPathFromSettings();
	CPatcherWindow patcherWindow(gameLocationPath, patchDownloadLocationPath);
	patcherWindow.DoModal();
}

bool CPatchProcess::IsGameUpToDate()
{
	auto gameLocationPath = Utils::GetGameLocationPathFromSettings();
	auto gameVerPath = gameLocationPath / "game.ver";

	try
	{
		auto inputStream = Framework::CreateInputStdStream(gameVerPath.native());
		auto gameVersion = inputStream.ReadString();
		return (gameVersion == FFXIV_GAME_VERSION);
	}
	catch(...)
	{
		return false;
	}
}

void CPatchProcess::CheckGameVersionAndStartUpdate()
{
	try
	{
		auto gameLocationPath = Utils::GetGameLocationPathFromSettings();
		if(!Utils::IsValidGameLocationPath(gameLocationPath))
		{
			return;
		}

		if(!IsGameUpToDate())
		{
			OSVERSIONINFO versionInfo = {};
			versionInfo.dwOSVersionInfoSize = sizeof(OSVERSIONINFO);
			GetVersionEx(&versionInfo);
			bool elevationRequired = (versionInfo.dwMajorVersion >= 6);

			int pressedButton = MessageBox(NULL,
				_T("The launcher has detected that your game is not up to date. Would you like to update it to v1.23b?"),
				APP_NAME, MB_YESNO | MB_ICONWARNING);
			if(pressedButton == IDYES)
			{
				CAppConfig::GetInstance().Save();

				TCHAR moduleName[MAX_PATH];
				GetModuleFileName(GetModuleHandle(NULL), moduleName, MAX_PATH);
				SHELLEXECUTEINFO sei;
				memset(&sei, 0, sizeof(SHELLEXECUTEINFO));
				sei.cbSize = sizeof(SHELLEXECUTEINFO);
				sei.lpVerb = elevationRequired ? _T("runas") : NULL;
				sei.nShow = SW_SHOWNORMAL;
				sei.lpParameters = PARAMETER_UPDATE_GAME;
				sei.lpFile = moduleName;
				ShellExecuteEx(&sei);

				ExitProcess(0);
			}
		}
	}
	catch(...)
	{
		//Failed to update the game somehow
	}
}
