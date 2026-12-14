// Win64 private package entry. A genuine Windows picker; no Android work in this process.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <commdlg.h>
#include <string>
#include <vector>
using W=std::wstring;
int WINAPI wWinMain(HINSTANCE,HINSTANCE,PWSTR,int){
 wchar_t self[32768]{};DWORD n=GetModuleFileNameW(nullptr,self,32768);
 if(!n||n>=32768)return 2;
 W base(self,n);auto back=base.find_last_of(L"\\");if(back==W::npos)return 2;base.resize(back);
 std::vector<wchar_t> file(32768);OPENFILENAMEW pick{};
 pick.lStructSize=sizeof(pick);pick.lpstrFile=file.data();pick.nMaxFile=static_cast<DWORD>(file.size());
 pick.lpstrFilter=L"Android APK (*.apk)\0*.apk\0\0";pick.lpstrTitle=L"APKBridge: select a private owned APK";pick.nFilterIndex=1;
 pick.Flags=OFN_EXPLORER|OFN_NOCHANGEDIR|OFN_FILEMUSTEXIST|OFN_PATHMUSTEXIST|OFN_HIDEREADONLY|OFN_DONTADDTORECENT;
 if(!GetOpenFileNameW(&pick)){if(CommDlgExtendedError()){MessageBoxW(nullptr,L"The Windows file picker could not open.",L"APKBridge",MB_OK|MB_ICONERROR);return 2;}return 0;}
 W apk(file.data());if(apk.empty()||apk.find(L'"')!=W::npos)return 2;
 W java=base+L"\\jre\\bin\\javaw.exe";
 W args=L"\""+java+L"\" -Xmx512m -cp \"app;lib/*\" OwnedPackageLaunch ";
 args+=L"\""+apk+L"\"";
 STARTUPINFOW si{};si.cb=sizeof(si);PROCESS_INFORMATION pi{};
 if(!CreateProcessW(java.c_str(),args.data(),nullptr,nullptr,FALSE,0,nullptr,base.c_str(),&si,&pi)){
  MessageBoxW(nullptr,L"APKBridge could not start its bundled Windows runtime.",L"APKBridge",MB_OK|MB_ICONERROR);return 3;}
 CloseHandle(pi.hThread);DWORD code=3;WaitForSingleObject(pi.hProcess,INFINITE);GetExitCodeProcess(pi.hProcess,&code);CloseHandle(pi.hProcess);return static_cast<int>(code);
}
