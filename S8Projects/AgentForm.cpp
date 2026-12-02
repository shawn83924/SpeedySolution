//---------------------------------------------------------------------------

#include <vcl.h>
#pragma hdrstop
#include "UFC.h"
#include "iniFile.h"
#include "AgentForm.h"
#include "MDComponentStrings.hpp"
#include <Registry.hpp>
//---------------------------------------------------------------------------
#pragma package(smart_init)
#pragma resource "*.dfm"
//---------------------------------------------------------------------------
#define MAIN_EXE       "兆期Atrade+.exe"
#define PREV_EXE       "兆期Atrade+Prev.exe"
#define NEW_EXE        "兆期Atrade+.ex_"
#define UPDATE_FILES   "FileList.ini"
//---------------------------------------------------------------------------
TAgentMain *AgentMain;
//------------------------------------------------------------------------------
void FileVersion( const char* FileName, String& VerStr )
{   // Reading version number....
	DWORD Version,n;
	AnsiString CheckFile( FileName );

	if( (n = GetFileVersionInfoSizeA( CheckFile.c_str(), NULL)) > 0 ) ///< File contains version information.
	{
		char *pBuf = new char[ n ];
		VS_FIXEDFILEINFO *vsinfo;
		UINT Len;

		GetFileVersionInfoA( CheckFile.c_str(), 0, n, pBuf);
		if( VerQueryValueA( pBuf, "\\", (void **)&vsinfo, &Len))
		{
			int MajorVersion = HIWORD(vsinfo->dwFileVersionMS)%100;
			int MinorVersion = LOWORD(vsinfo->dwFileVersionMS)%100;
			int Release      = HIWORD(vsinfo->dwFileVersionLS)%100;
			int Build        = LOWORD(vsinfo->dwFileVersionLS)%100;

			VerStr.printf( L"%02d.%02d.%02d", MajorVersion, MinorVersion, Release );
		}
		else
			VerStr = L"00.00.00";
		delete [] pBuf;
	}
	else
		VerStr = L"00.00.00";
}
//------------------------------------------------------------------------------
void RegisterDlls( void )
{
	UFC::UiniFile ini( UPDATE_FILES, true );
	UFC::Section* iniSection;
	UFC::AnsiString SectionName,Value;

	for( int i = 0; i < ini.SectionCount(); i++ )
	{
		if( (iniSection = ini.GetSection( i )) != NULL )
		{
			SectionName = iniSection->GetSectionName();
			if( SectionName.AnsiCompare("Host") != 0 &&
				iniSection->GetValue( "Register", Value )== true &&  Value.ToInt() == 1 )
			{
				UFC::AnsiString CMD;
				String dllName( SectionName.c_str() );
				String Msg,VerStr;

				Msg.printf( L"註冊動態連結庫:%s", dllName );
				AgentMain->Memo->Lines->Add( Msg );
				FileVersion( SectionName.c_str(), VerStr );
				Msg.printf( L"版本[%s]",VerStr );
				AgentMain->Memo->Lines->Add( Msg );
				Application->ProcessMessages();
				CMD.Printf( "regsvr32 /s %s", SectionName.c_str() );
				system( CMD.c_str());
			}
		}
	}
}
//------------------------------------------------------------------------------
/// 搬移檔案, 若檔案仍被佔用則重試 (最多約 10 秒).
/// 失敗時回傳 false, 並由 Err 傳回 GetLastError() 的錯誤碼.
static bool MoveFileRetry( const char* From, const char* To, DWORD& Err )
{
	Err = 0;
	for( int i = 0; i < 20; i++ )
	{
		if( MoveFileExA( From, To, MOVEFILE_REPLACE_EXISTING ) )
			return true;
		Err = GetLastError();
		if( Err != ERROR_SHARING_VIOLATION && Err != ERROR_ACCESS_DENIED && Err != ERROR_LOCK_VIOLATION )
			break;  ///< 不是被佔用造成的錯誤, 重試也沒用.
		Sleep( 500 );
		Application->ProcessMessages();
	}
	return false;
}
//------------------------------------------------------------------------------
/// 將 Files 內所有檔名去掉結尾 ExtLen 個字元後改名, 失敗的寫到 Memo 並回傳 false.
static bool RenameDownloadedFiles( UFC::PStringList& Files, int ExtLen )
{
	bool Success = true;

	for( int i=0;i< Files.ItemCount(); i ++)
	{
		UFC::AnsiString OrgFile = Files[i];
		UFC::AnsiString NewFile = UFC::AnsiString( OrgFile.c_str(), OrgFile.Length() - ExtLen );
		DWORD Err;

		if( MoveFileRetry( OrgFile.c_str(), NewFile.c_str(), Err ) == false )
		{
			String Msg;
			Msg.printf( L"無法更新檔案 %s: %s", String( NewFile.c_str() ).c_str(), SysErrorMessage( Err ).c_str() );
			AgentMain->Memo->Lines->Add( Msg );
			Success = false;
		}
	}
	return Success;
}
//------------------------------------------------------------------------------
/// 取得檔案的完整版本號 (例如 3.3.16.4), 讀取失敗時回傳空字串.
static String FileVersionString( const String& FileName )
{
	DWORD  Handle = 0;
	DWORD  Size   = GetFileVersionInfoSizeW( FileName.c_str(), &Handle );
	String VerStr;

	if( Size > 0 )
	{
		BYTE*             pBuf = new BYTE[ Size ];
		VS_FIXEDFILEINFO* Info = NULL;
		UINT              Len  = 0;

		if( GetFileVersionInfoW( FileName.c_str(), 0, Size, pBuf ) &&
			VerQueryValueW( pBuf, L"\\", (void**)&Info, &Len ) && Info != NULL )
		{
			VerStr.printf( L"%d.%d.%d.%d", HIWORD( Info->dwFileVersionMS ), LOWORD( Info->dwFileVersionMS ),
										   HIWORD( Info->dwFileVersionLS ), LOWORD( Info->dwFileVersionLS ) );
		}
		delete [] pBuf;
	}
	return VerStr;
}
//------------------------------------------------------------------------------
/// 計算資料夾 (含子資料夾) 內所有檔案的總大小 (bytes).
static __int64 DirectorySize( const String& Dir )
{
	String     Path  = IncludeTrailingPathDelimiter( Dir );
	__int64    Total = 0;
	TSearchRec sr;

	if( FindFirst( Path + L"*", faAnyFile, sr ) == 0 )
	{
		do
		{
			if( sr.Name == L"." || sr.Name == L".." )
				continue;
			if( ( sr.Attr & faDirectory ) != 0 )
				Total += DirectorySize( Path + sr.Name );
			else
				Total += sr.Size;
		} while( FindNext( sr ) == 0 );
		FindClose( sr );
	}
	return Total;
}
//------------------------------------------------------------------------------
/// 在 Root 的 Uninstall 機碼中, 尋找 InstallLocation 為 AppDir 的項目, 更新版本號、安裝日期與大小.
/// View 為 KEY_WOW64_32KEY / KEY_WOW64_64KEY / 0, 指定要使用 32 或 64 位元的登錄檢視.
/// 回傳 1: 已更新, 0: 找不到對應的項目, -1: 找到項目但無法寫入.
static int UpdateUninstallKey( HKEY Root, unsigned View, const String& AppDir,
							   const String& Version, const String& Today, int SizeKB )
{
	const String UNINSTALL_KEY = L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall";
	TRegistry*   Reg    = new TRegistry( KEY_READ | View );
	TStringList* Names  = new TStringList;
	int          Result = 0;

	try
	{
		Reg->RootKey = Root;
		if( Reg->OpenKey( UNINSTALL_KEY, false ) == true )
		{
			Reg->GetKeyNames( Names );
			Reg->CloseKey();
		}

		for( int i = 0; i < Names->Count && Result == 0; i++ )
		{
			String Key = UNINSTALL_KEY + L"\\" + Names->Strings[i];
			String Location;

			Reg->Access = KEY_READ | View;
			if( Reg->OpenKey( Key, false ) == false )
				continue;
			if( Reg->ValueExists( L"InstallLocation" ) == true &&
				Reg->GetDataType( L"InstallLocation" ) == rdString )
				Location = Reg->ReadString( L"InstallLocation" );
			Reg->CloseKey();
			if( Location.IsEmpty() == true ||
				SameText( ExcludeTrailingPathDelimiter( Location ), AppDir ) == false )
				continue;

			Reg->Access = KEY_READ | KEY_WRITE | View;
			if( Reg->OpenKey( Key, false ) == false )
			{
				Result = -1;
				break;
			}
			if( Version.IsEmpty() == false )
				Reg->WriteString( L"DisplayVersion", Version );
			Reg->WriteString( L"InstallDate", Today );
			if( SizeKB > 0 )
				Reg->WriteInteger( L"EstimatedSize", SizeKB );
			Reg->CloseKey();
			Result = 1;
		}
	}
	__finally
	{
		delete Names;
		delete Reg;
	}
	return Result;
}
//------------------------------------------------------------------------------
/// 主程式更新後, 同步更新 Windows「已安裝的應用程式」顯示的版本號、安裝日期與大小.
/// 安裝程式 (Inno Setup) 將這些資料寫在 HKLM, 需以系統管理員身分執行
/// (RestartAgent.cbproj 已將執行層級設為 requireAdministrator).
static void UpdateInstalledAppInfo( void )
{
	const String AppDir  = ExcludeTrailingPathDelimiter( ExtractFilePath( Application->ExeName ) );
	const String Version = FileVersionString( IncludeTrailingPathDelimiter( AppDir ) + String( MAIN_EXE ) );
	const String Today   = FormatDateTime( L"yyyymmdd", Now() );
	const int    SizeKB  = (int)( DirectorySize( AppDir ) / 1024 );
	const HKEY     Roots[] = { HKEY_LOCAL_MACHINE, HKEY_LOCAL_MACHINE, HKEY_CURRENT_USER };
	const unsigned Views[] = { KEY_WOW64_32KEY,    KEY_WOW64_64KEY,    0                 };
	int Result = 0;

	try
	{
		for( int i = 0; i < 3 && Result == 0; i++ )
			Result = UpdateUninstallKey( Roots[i], Views[i], AppDir, Version, Today, SizeKB );
	}
	catch( Exception& e )
	{
		AgentMain->Memo->Lines->Add( L"更新安裝資訊失敗: " + e.Message );
		return;
	}
	if( Result > 0 )
		AgentMain->Memo->Lines->Add( L"已更新安裝資訊[" + Version + L"]" );
	else if( Result < 0 )
		AgentMain->Memo->Lines->Add( L"無法寫入安裝資訊, 請確認是否以系統管理員身分執行." );
	else
		AgentMain->Memo->Lines->Add( L"找不到安裝資訊, 略過更新." );
}
//---------------------------------------------------------------------------
__fastcall TAgentMain::TAgentMain(TComponent* Owner)
	: TForm(Owner)
{
	///< 以系統管理員身分啟動時, 工作目錄不一定是程式所在的資料夾.
	///< 之後的檔案操作都使用相對路徑, 先切換到程式所在的資料夾.
	SetCurrentDir( ExtractFilePath( Application->ExeName ) );
}
//---------------------------------------------------------------------------
void __fastcall TAgentMain::OKButtonClick(TObject *Sender)
{
    Close();
}
//---------------------------------------------------------------------------
void __fastcall TAgentMain::FormShow(TObject *Sender)
{
	Memo->Lines->Clear();
	Memo->Lines->Add( L"等待" + Mdcomponentstrings_MD_SpeedyUnify_AppName + L"程式停止...");
	OKButton->Enabled = false;
	CheckProcessTimer->Enabled = true;
}
//---------------------------------------------------------------------------
void __fastcall TAgentMain::CheckProcessTimerTimer(TObject *Sender)
{
	HANDLE hMutex;
	const char* pMUTEX_NAME = "Atradeplus"; ///< 與 兆期Atrade+.cpp 主程式建立的 mutex 名稱一致, 勿更改

	CheckProcessTimer->Enabled = false;
	if(( hMutex = OpenMutexA( MUTEX_ALL_ACCESS, FALSE, pMUTEX_NAME ))!=NULL)
	{
		 WaitForSingleObject(hMutex, INFINITE); /// Wait for application stopped.
		 CloseHandle( hMutex );
	}
	Sleep( 500 );
	Memo->Lines->Add( Mdcomponentstrings_MD_SpeedyUnify_AppName + L"程式已停止.");
	UpdateTimer->Enabled = true;
}
//---------------------------------------------------------------------------

void __fastcall TAgentMain::UpdateTimerTimer(TObject *Sender)
{
	UFC::PStringList Files;
	bool Success = true;

	UpdateTimer->Enabled = false;
	RegisterDlls();

	if( UFC::FileExists( NEW_EXE ) == TRUE ) /// File 兆期Atrade+.ex_ exists
	{
		String VerStr;
		String Msg;
		DWORD  Err;
		///< Backup the old version. 兆期Atrade+.exe -> 兆期Atrade+Prev.exe
		FileVersion( MAIN_EXE, VerStr );
		AgentMain->Memo->Lines->Add( L"更新 " + Mdcomponentstrings_MD_SpeedyUnify_AppName);
		Msg.printf( L"移除舊版[%s]", VerStr.c_str() );
		AgentMain->Memo->Lines->Add( Msg );
		if( UFC::FileExists( MAIN_EXE ) == TRUE &&
			MoveFileRetry( MAIN_EXE, PREV_EXE, Err ) == false ) ///< Rename old EXE file
		{
			Msg.printf( L"無法備份舊版主程式 %s: %s", String( MAIN_EXE ).c_str(), SysErrorMessage( Err ).c_str() );
			AgentMain->Memo->Lines->Add( Msg );
			Success = false;
		}
		else if( MoveFileRetry( NEW_EXE, MAIN_EXE, Err ) == false ) // 兆期Atrade+.ex_ > 兆期Atrade+.exe
		{
			Msg.printf( L"無法更新主程式 %s: %s", String( MAIN_EXE ).c_str(), SysErrorMessage( Err ).c_str() );
			AgentMain->Memo->Lines->Add( Msg );
			///< 還原舊版, 避免主程式消失.
			if( UFC::FileExists( PREV_EXE ) == TRUE && UFC::FileExists( MAIN_EXE ) == FALSE )
				MoveFileExA( PREV_EXE, MAIN_EXE, MOVEFILE_REPLACE_EXISTING );
			Success = false;
		}
		else
		{
			FileVersion( MAIN_EXE, VerStr );
			Msg.printf( L"更新成新版[%s]", VerStr.c_str() );
			AgentMain->Memo->Lines->Add( Msg );
			UpdateInstalledAppInfo();
		}
	}
	else
		AgentMain->Memo->Lines->Add( Mdcomponentstrings_MD_SpeedyUnify_AppName + L"主程式並無更新." );
	///< Rename all *.*.download to *.*
	UFC::FileList( ".", "*.download", Files );
	if( RenameDownloadedFiles( Files, 9 ) == false )
		Success = false;
	///< Rename all *.*.upd to *.*
	UFC::FileList( ".", "*.upd", Files );
	if( RenameDownloadedFiles( Files, 4 ) == false )
		Success = false;
	///< Remove all old *.log file in log directory.
	UFC::FileList( "log", "*.log", Files );
	for( int i=0;i< Files.ItemCount(); i ++)
	{
		UFC::AnsiString DelFile = "log\\" + Files[i];
		UFC::RemoveFile( DelFile );
	}
	if( Success == true )
	{
		AgentMain->Memo->Lines->Add( L"程式更新完畢!" );
		AgentMain->Memo->Lines->Add( L"請重新啟動 " + Mdcomponentstrings_MD_SpeedyUnify_AppName + L"." );
		OKButton->Enabled = true;
	}
	else
	{
		String Msg = L"程式更新失敗!\n請確認 " + Mdcomponentstrings_MD_SpeedyUnify_AppName +
					 L" 已完全關閉後重新執行更新, 若仍失敗請重新安裝.";
		AgentMain->Memo->Lines->Add( L"程式更新失敗!" );
		OKButton->Enabled = true;
		MessageDlg( Msg, mtError, TMsgDlgButtons() << mbOK, 0 );
	}
}
//---------------------------------------------------------------------------

