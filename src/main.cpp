#define _WIN32_WINNT 0x0A00
#include <windows.h>
#include <windowsx.h>
#include <shellapi.h>
#include <commctrl.h>
#include <shlobj.h>
#include <winhttp.h>
#include <stdio.h>
#include <math.h>
#include <string>
#include <vector>
#include <algorithm>
#pragma comment(lib,"shell32.lib")
#pragma comment(lib,"comctl32.lib")
#pragma comment(lib,"winhttp.lib")

static const wchar_t* APP=L"HealthDiskWin";
static const UINT WM_TRAY=WM_USER+1;
static const UINT WM_SMART_DONE=WM_USER+2;
static const int ID_OPEN=1001, ID_REFRESH=1002, ID_EXIT=1003;
static const int ID_PREV=1010, ID_NEXT=1011, ID_THEME=1012, ID_UPDATE=1013;

static std::wstring Fmt(const wchar_t* f,...){wchar_t b[512];va_list a;va_start(a,f);_vsnwprintf_s(b,512,f,a);va_end(a);return b;}
static std::wstring A2W(const char* s){if(!s)return L"";int n=MultiByteToWideChar(CP_UTF8,0,s,-1,0,0);std::wstring r(n?n-1:0,L'\0');if(n)MultiByteToWideChar(CP_UTF8,0,s,-1,&r[0],n);return r;}
static std::string W2A(const wchar_t* s){if(!s)return "";int n=WideCharToMultiByte(CP_UTF8,0,s,-1,0,0,0,0);std::string r(n?n-1:0,'\0');if(n)WideCharToMultiByte(CP_UTF8,0,s,-1,&r[0],n,0,0);return r;}
static bool IsAdmin(){SID_IDENTIFIER_AUTHORITY nt=SECURITY_NT_AUTHORITY;PSID sid=0;if(!AllocateAndInitializeSid(&nt,2,SECURITY_BUILTIN_DOMAIN_RID,DOMAIN_ALIAS_RID_ADMINS,0,0,0,0,0,0,&sid))return false;BOOL m=FALSE;CheckTokenMembership(0,sid,&m);FreeSid(sid);return m!=FALSE;}
static std::wstring g_ctlPath;
static std::wstring SpecialDir(int csidl){
 wchar_t p[MAX_PATH]={};
 if(SHGetFolderPathW(0,csidl,0,SHGFP_TYPE_CURRENT,p)==S_OK&&p[0])return p;
 return L"";
}
static bool ExtractCtl(){
 std::wstring pf=SpecialDir(CSIDL_PROGRAM_FILES);
 if(!pf.empty()){
  std::wstring installed=pf+L"\\smartmontools\\bin\\smartctl-nc.exe";
  if(GetFileAttributesW(installed.c_str())!=INVALID_FILE_ATTRIBUTES){g_ctlPath=installed;return true;}
 }
 std::wstring la=SpecialDir(CSIDL_LOCAL_APPDATA);
 if(la.empty())return false;
 g_ctlPath=la+L"\\HealthDiskWin_smartctl.exe";
 if(GetFileAttributesW(g_ctlPath.c_str())!=INVALID_FILE_ATTRIBUTES)return true;
 HMODULE mod=GetModuleHandleW(0);
 HRSRC hr=FindResourceW(mod,MAKEINTRESOURCEW(201),RT_RCDATA);
 if(!hr)return false;
 DWORD sz=SizeofResource(mod,hr);
 HGLOBAL hg=LoadResource(mod,hr);
 void* p=hg?LockResource(hg):0;
 if(!p||!sz)return false;
 HANDLE f=CreateFileW(g_ctlPath.c_str(),GENERIC_WRITE,0,0,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,0);
 if(f==INVALID_HANDLE_VALUE)return false;
 DWORD wr=0;BOOL ok=WriteFile(f,p,sz,&wr,0);CloseHandle(f);
 return ok&&wr==sz;
}
struct Attr{int id=-1;std::wstring name;int current=-1,worst=-1,thresh=-1;unsigned long long raw=0;};
struct AttrDesc{const wchar_t* key;const wchar_t* text;};
static const AttrDesc descriptions[]={
 {L"01",L"Частота ошибок чтения; ненулевое значение — проблемы с чтением."},
 {L"03",L"Время раскрутки шпинделя, мс; рост — износ подшипника."},
 {L"04",L"Число циклов включения/остановки шпинделя."},
 {L"05",L"Перепереназначенные сектора; >0 — признак износа."},
 {L"07",L"Ошибки позиционирования головки; рост — износ."},
 {L"09",L"Суммарное время работы диска в часах."},
 {L"0A",L"Повторные попытки раскрутки; >0 — признак износа."},
 {L"0B",L"Число повторных калибровок головки."},
 {L"0C",L"Число циклов включения питания."},
 {L"C0",L"Аварийные отключения с парковкой головок."},
 {L"C1",L"Циклы загрузки/парковки головок."},
 {L"C2",L"Текущая температура диска, °C."},
 {L"B1",L"Износ ячеек NAND (SSD); меньше ресурс — больше износ."},
 {L"B3",L"Число использованных резервных блоков памяти."},
 {L"B5",L"Число неудачных операций записи ячеек."},
 {L"B7",L"Число неудачных операций стирания блоков."},
 {L"BB",L"Число неисправимых ошибок; тревожный признак."},
 {L"C7",L"Ошибки CRC на интерфейсе; часто — проблема кабеля."},
 {L"E7",L"Оставшийся ресурс SSD по оценке производителя."},
 {L"F1",L"Общее число записанных логических блоков."},
 {L"F2",L"Общее число прочитанных логических блоков."},
 {L"Critical Warning",L"0 — норма; ненулевое — проблема с массивом/нагревом."},
 {L"Available Spare (%)",L"Доступный резерв NAND; падение ниже порога — износ."},
 {L"Available Spare Threshold (%)",L"Порог резерва, ниже которого диск изношен."},
 {L"Percentage Used (%)",L"Использованный ресурс NAND от расчётного ресурса."},
 {L"Temperature (°C)",L"Температура контроллера NVMe, °C."},
 {L"Data Units Read",L"Прочитано данных; 1 unit = 512 × 1000 блоков."},
 {L"Data Units Written",L"Записано данных; 1 unit = 512 × 1000 блоков."},
 {L"Power Cycles",L"Число включений питания NVMe-диска."},
 {L"Power On Hours",L"Суммарное время работы NVMe-диска в часах."},
 {L"Unsafe Shutdowns",L"Число отключений без корректного завершения."},
 {L"Media Errors",L"Число неисправимых ошибок чтения носителя."},
 {L"Error Log Entries",L"Число записей в журнале ошибок NVMe."},
};
static std::wstring AttrDescFor(const Attr& a){
 std::wstring key=a.id>=0?Fmt(L"%02X",a.id):a.name;
 for(size_t i=0;i<sizeof(descriptions)/sizeof(descriptions[0]);i++)
  if(key==descriptions[i].key)return descriptions[i].text;
 return L"";
}
struct Disk{
 std::wstring name=L"Диск";std::wstring model=L"";unsigned long long bytes=0;bool ssd=false;
 unsigned long long hours=0;double used=-1;unsigned long long tbw=0;bool smartOk=false;
 std::wstring dev;
 std::wstring serial,firmware,proto;
 long long cycles=0,temp=0;
 unsigned long long realloc=0,reallEv=0,pending=0,uncorrect=0,crc=0;
 bool hdd=false;
 std::vector<Attr> attrs;
};
static std::wstring DiskSummary(const Disk& d){
 std::wstring s;
 if(d.ssd){
  s=L"SSD";
  if(d.used>=0)s+=Fmt(L", износ %.0f%%",d.used*100);
 }else if(d.hdd)s=L"HDD";
 else s=L"Диск";
 if(d.hours)s+=Fmt(L", %llu ч",d.hours);
 if(d.temp)s+=Fmt(L", %lld °C",d.temp);
 if(d.smartOk)s+=L", SMART OK";
 if(d.hdd&&d.realloc)s+=Fmt(L", переназначенных секторов %llu",d.realloc);
 bool good=d.smartOk&&(!d.hdd||!d.realloc&&!d.reallEv&&!d.pending&&!d.uncorrect&&!d.crc)
                  &&(!d.ssd||d.used<0||d.used<0.90);
 s+=good?L" — состояние хорошее":L" — есть отклонения";
 return s;
}
static std::vector<Disk> disks;
static size_t currentDisk=0;
static std::vector<int> expanded;
static CRITICAL_SECTION g_dataCS;
static void SpawnThread(LPTHREAD_START_ROUTINE fn){
 HANDLE h=CreateThread(0,0,fn,0,0,0);
 if(h)CloseHandle(h); // thread runs independently
}
static bool NextDisk(){EnterCriticalSection(&g_dataCS);bool r=false;if(!disks.empty()){currentDisk=(currentDisk+1)%disks.size();expanded.clear();r=true;}LeaveCriticalSection(&g_dataCS);return r;}
static bool PrevDisk(){EnterCriticalSection(&g_dataCS);bool r=false;if(!disks.empty()){currentDisk=(currentDisk+disks.size()-1)%disks.size();expanded.clear();r=true;}LeaveCriticalSection(&g_dataCS);return r;}
static std::wstring JStr(const std::wstring& j,const wchar_t* key){
 std::wstring k=std::wstring(L"\"")+key+L"\"";
 size_t p=j.find(k);if(p==std::wstring::npos)return L"";
 p=j.find(L':',p+k.size());if(p==std::wstring::npos)return L"";
 p=j.find(L'\"',p+1);if(p==std::wstring::npos)return L"";
 size_t e=j.find(L'\"',p+1);if(e==std::wstring::npos)return L"";
 return j.substr(p+1,e-p-1);
}
static double JNum(const std::wstring& j,const wchar_t* key,double def=-1){
 std::wstring k=std::wstring(L"\"")+key+L"\"";
 size_t p=j.find(k);if(p==std::wstring::npos)return def;
 p=j.find(L':',p+k.size());if(p==std::wstring::npos)return def;
 size_t s=p+1;while(s<j.size()&&(j[s]==L' '||j[s]==L'\t'))s++;
 size_t e=s;while(e<j.size()&&(isdigit((unsigned char)j[e])||j[e]==L'.'||j[e]==L'-'))e++;
 if(e==s)return def;
 return _wtof(j.substr(s,e-s).c_str());
}
static double JNested(const std::wstring& j,const wchar_t* obj,const wchar_t* key,double def=-1){
 size_t p=j.find(std::wstring(L"\"")+obj+L"\"");
 if(p==std::wstring::npos)return def;
 size_t o=j.find(L'{',p),e=j.find(L'}',o);
 if(o==std::wstring::npos||e==std::wstring::npos)return def;
 return JNum(j.substr(o,e-o+1),key,def);
}
static int JBool(const std::wstring& j,const wchar_t* obj,const wchar_t* key){
 size_t p=j.find(std::wstring(L"\"")+obj+L"\"");if(p==std::wstring::npos)return -1;
 size_t o=j.find(L'{',p),e=j.find(L'}',o);if(o==std::wstring::npos||e==std::wstring::npos)return -1;
 std::wstring s=j.substr(o,e-o+1);
 size_t k=s.find(std::wstring(L"\"")+key+L"\"");if(k==std::wstring::npos)return -1;
 size_t c=s.find(L':',k);if(c==std::wstring::npos)return -1;
 size_t q=c+1;while(q<s.size()&&(s[q]==L' '||s[q]==L'\t'))q++;
 if(s.compare(q,4,L"true")==0)return 1;
 if(s.compare(q,5,L"false")==0)return 0;
 return -1;
}
static std::wstring Slice(const std::wstring& j,size_t from,wchar_t open,wchar_t close){
 size_t s=j.find(open,from);if(s==std::wstring::npos)return L"";
 int d=0;for(size_t i=s;i<j.size();i++){if(j[i]==open)d++;else if(j[i]==close){if(--d==0)return j.substr(s,i-s+1);}}
 return L"";
}
static void ReadAtaAttributes(const std::wstring& j,std::vector<Attr>& out){
 size_t p=j.find(L"\"ata_smart_attributes\"");if(p==std::wstring::npos)return;
 std::wstring tbl=Slice(j,p,L'[',L']');if(tbl.empty())return;
 int d=0;size_t s=0;
 for(size_t i=0;i<tbl.size();i++){
  if(tbl[i]==L'{'){if(!d)s=i;d++;}
  else if(tbl[i]==L'}'){if(--d==0){
   std::wstring o=tbl.substr(s,i-s+1);Attr a;
   a.id=(int)JNum(o,L"id",-1);
   a.name=JStr(o,L"name");
   a.current=(int)JNum(o,L"value",-1);
   a.worst=(int)JNum(o,L"worst",-1);
   a.thresh=(int)JNum(o,L"thresh",-1);
   size_t r=o.find(L"\"raw\"");
   if(r!=std::wstring::npos){std::wstring ro=Slice(o,r,L'{',L'}');if(!ro.empty())a.raw=(unsigned long long)JNum(ro,L"value",0);}
   out.push_back(a);}}
 }
}
static void ReadNvmeAttributes(const std::wstring& j,std::vector<Attr>& out){
 size_t p=j.find(L"\"nvme_smart_health_information_log\"");if(p==std::wstring::npos)return;
 std::wstring o=Slice(j,p,L'{',L'}');if(o.empty())return;
 struct F{const wchar_t* k;const wchar_t* label;};
 static const F fs[]={
  {L"critical_warning",L"Critical Warning"},{L"available_spare",L"Available Spare (%)"},
  {L"available_spare_threshold",L"Available Spare Threshold (%)"},{L"percentage_used",L"Percentage Used (%)"},
  {L"temperature",L"Temperature (°C)"},{L"data_units_read",L"Data Units Read"},
  {L"data_units_written",L"Data Units Written"},{L"power_cycles",L"Power Cycles"},
  {L"power_on_hours",L"Power On Hours"},{L"unsafe_shutdowns",L"Unsafe Shutdowns"},
  {L"media_errors",L"Media Errors"},{L"num_err_log_entries",L"Error Log Entries"}};
 for(size_t i=0;i<sizeof(fs)/sizeof(fs[0]);i++){
  double v=JNum(o,fs[i].k,-1);if(v<0)continue; // genuinely absent -> skip, no invention
  Attr a;a.name=fs[i].label;a.raw=(unsigned long long)v;
  a.current=(int)v;a.worst=(int)v; // NVMe has no normalized history
  if(wcscmp(fs[i].k,L"available_spare")==0){double t=JNum(o,L"available_spare_threshold",-1);if(t>=0)a.thresh=(int)t;}
  out.push_back(a);
 }
}
static bool AttrExists(const std::wstring& j,int id){
 wchar_t key[32];_snwprintf_s(key,32,L"\"id\": %d",id);
 size_t kl=wcslen(key),p=0;
 for(;;){
  p=j.find(key,p);if(p==std::wstring::npos)return false;
  size_t a=p+kl;if(a>=j.size()||!isdigit((unsigned char)j[a]))return true;
  p=a;
 }
}
static bool HasSsdWearAttr(const std::wstring& j){
 static const int ids[]={173,177,231,232,233};
 for(int i=0;i<5;i++)if(AttrExists(j,ids[i]))return true;
 return false;
}
static unsigned long long AttrRaw(const std::wstring& j,int id){
 wchar_t key[32];_snwprintf_s(key,32,L"\"id\": %d",id);
 size_t kl=wcslen(key),p=0;
 for(;;){
  p=j.find(key,p);if(p==std::wstring::npos)return 0;
  size_t a=p+kl;if(a>=j.size()||!isdigit((unsigned char)j[a]))break; // skip "id": 50 etc.
  p=a;
 }
 size_t e=j.find(L"\"raw\"",p);if(e==std::wstring::npos)return 0;
 size_t v=j.find(L"\"value\"",e);if(v==std::wstring::npos)return 0;
 v=j.find(L':',v+7);if(v==std::wstring::npos)return 0;
 size_t s=v+1;while(s<j.size()&&j[s]==L' ')s++;
 size_t z=s;while(z<j.size()&&isdigit((unsigned char)j[z]))z++;
 return z>s?_wtoi64(j.substr(s,z-s).c_str()):0;
}
static std::wstring RunCtl(const std::wstring& dev){
 if(g_ctlPath.empty())return L"";
 std::wstring cmd=L"\""+g_ctlPath+L"\" -j -a \""+dev+L"\"";
 SECURITY_ATTRIBUTES sa={};sa.nLength=sizeof(sa);sa.bInheritHandle=TRUE;
 HANDLE rh=0,wh=0;
 if(!CreatePipe(&rh,&wh,&sa,0))return L"";
 SetHandleInformation(rh,HANDLE_FLAG_INHERIT,0);
 STARTUPINFOW si={};si.cb=sizeof(si);si.dwFlags=STARTF_USESTDHANDLES|STARTF_USESHOWWINDOW;
 si.hStdOutput=wh;si.hStdError=wh;si.wShowWindow=SW_HIDE;
 PROCESS_INFORMATION pi={};
 std::vector<wchar_t> buf(cmd.begin(),cmd.end());buf.push_back(0);
 BOOL ok=CreateProcessW(0,buf.data(),0,0,TRUE,CREATE_NO_WINDOW,0,0,&si,&pi);
 DWORD err=GetLastError();
 CloseHandle(wh); // parent must close write end or ReadFile never sees EOF
 std::wstring out;
 if(ok){
  char cb[8192];DWORD got=0;
  for(;;){BOOL r=ReadFile(rh,cb,sizeof(cb)-1,&got,0);if(!r||!got)break;cb[got]=0;out+=A2W(cb);}
  WaitForSingleObject(pi.hProcess,15000);
  CloseHandle(pi.hProcess);CloseHandle(pi.hThread);
 }else out=Fmt(L"CREATEFAIL %u",err);
 CloseHandle(rh);
 return out;
}
static void FillSmart(Disk& d){
 std::wstring j=RunCtl(d.dev);
 if(j.empty())return;
 d.model=JStr(j,L"model_name");
 if(d.model.empty())return; // error JSON: no device data
 d.serial=JStr(j,L"serial_number");
 d.firmware=JStr(j,L"firmware_version");
 d.proto=JStr(j,L"protocol");
 d.cycles=(long long)JNum(j,L"power_cycle_count",-1);
 if(d.cycles<0)d.cycles=(long long)JNum(j,L"power_cycles",-1);
 d.temp=(long long)JNested(j,L"temperature",L"current",-1);
 d.hours=(unsigned long long)JNested(j,L"power_on_time",L"hours",0);
 if(!d.hours)d.hours=AttrRaw(j,9); // SMART attribute 9 (HDD)
 d.smartOk=(JBool(j,L"smart_status",L"passed")==1);
 d.realloc=AttrRaw(j,5);d.reallEv=AttrRaw(j,196);d.pending=AttrRaw(j,197);d.uncorrect=AttrRaw(j,198);d.crc=AttrRaw(j,199);
 ReadAtaAttributes(j,d.attrs);ReadNvmeAttributes(j,d.attrs);
 double used=JNested(j,L"endurance_used",L"current_percent",-1);
 if(used<0)used=JNum(j,L"percentage_used",-1);
 if(used>=0&&used<=100)d.used=used/100.0; // stays -1 when the drive reports nothing
 std::wstring rot=JStr(j,L"rotation_rate");
 long rr=rot.empty()?0:_wtol(rot.c_str());
 bool nvme=(d.proto==L"NVMe")||(j.find(L"nvme_smart_health_information_log")!=std::wstring::npos);
 bool ssdWear=nvme||d.used>=0||HasSsdWearAttr(j);
 d.hdd=!ssdWear||rr>0;
 d.ssd=ssdWear&&!d.hdd;
}
static void Enumerate(){
 std::vector<Disk> disks;
 ExtractCtl();
 for(int i=0;i<8;i++){
  Disk d;d.dev=Fmt(L"/dev/sd%c",L'a'+i);
  wchar_t p[64];_snwprintf_s(p,64,L"\\\\.\\PhysicalDrive%d",i);
  HANDLE h=CreateFileW(p,GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE,0,OPEN_EXISTING,0,0);
  if(h!=INVALID_HANDLE_VALUE){
   DISK_GEOMETRY_EX geo={};DWORD ret=0;
   if(DeviceIoControl(h,IOCTL_DISK_GET_DRIVE_GEOMETRY_EX,0,0,&geo,sizeof(geo),&ret,0))d.bytes=geo.DiskSize.QuadPart;
   CloseHandle(h);
  }
  FillSmart(d);
  if(!d.model.empty())d.name=d.model;
  if(!d.model.empty()||d.bytes>0||d.hours>0)disks.push_back(d);
 }
 if(disks.empty()){
  DWORD mask=GetLogicalDrives();
  for(int i=0;i<26;i++){if(!(mask&(1<<i)))continue;
   wchar_t root[8];_snwprintf_s(root,8,L"%c:\\",L'A'+i);
   UINT t=GetDriveTypeW(root);if(t==DRIVE_CDROM||t==DRIVE_REMOTE||t==DRIVE_RAMDISK)continue;
   ULARGE_INTEGER f,to,fr;if(!GetDiskFreeSpaceExW(root,&f,&to,&fr))continue;
   Disk d;d.name=Fmt(L"%c:",L'A'+i);d.bytes=to.QuadPart;d.dev=Fmt(L"/dev/sd%c",L'a'+i);disks.push_back(d);}
 }
 EnterCriticalSection(&g_dataCS);
 disks=disks;
 if(currentDisk>=disks.size())currentDisk=0;
 LeaveCriticalSection(&g_dataCS);
}
static HWND mainWindow=0;
static void DoEnumerate(){
 Enumerate();
 if(mainWindow)PostMessageW(mainWindow,WM_SMART_DONE,0,0);
}
static COLORREF C(unsigned char r,unsigned char g,unsigned char b){return RGB(r,g,b);}
struct ColorRoles{
 bool dark=false;
 COLORREF primary=0,onPrimary=0,primaryContainer=0,onPrimaryContainer=0;
 COLORREF secondary=0,tertiary=0;
 COLORREF surface=0,onSurface=0,surfaceContainer=0,surfaceContainerHigh=0,onSurfaceVariant=0;
 COLORREF outline=0,outlineVariant=0;
 COLORREF good=RGB(16,137,62),warn=RGB(209,145,0),bad=RGB(196,49,49);
 HBRUSH hSurface=0,hContainer=0,hPrimaryContainer=0,hTrack=0;
 HPEN hOutline=0;
 void Set(bool d){
  dark=d;
  if(d){
   primary=C(208,188,255);onPrimary=C(56,30,114);primaryContainer=C(79,55,139);onPrimaryContainer=C(234,221,255);
   secondary=C(204,194,220);tertiary=C(239,184,200);
   surface=C(28,27,31);onSurface=C(230,225,229);surfaceContainer=C(43,41,48);surfaceContainerHigh=C(60,57,66);onSurfaceVariant=C(202,196,208);
   outline=C(147,143,153);outlineVariant=C(74,70,78);
  }else{
   primary=C(103,80,164);onPrimary=C(255,255,255);primaryContainer=C(234,221,255);onPrimaryContainer=C(33,0,93);
   secondary=C(98,91,113);tertiary=C(125,82,96);
   surface=C(253,247,255);onSurface=C(29,27,32);surfaceContainer=C(231,224,236);surfaceContainerHigh=C(220,212,226);onSurfaceVariant=C(74,71,79);
   outline=C(121,116,126);outlineVariant=C(202,196,208);
  }
  if(hSurface)DeleteObject(hSurface);if(hContainer)DeleteObject(hContainer);
  if(hPrimaryContainer)DeleteObject(hPrimaryContainer);if(hTrack)DeleteObject(hTrack);if(hOutline)DeleteObject(hOutline);
  hSurface=CreateSolidBrush(surface);hContainer=CreateSolidBrush(surfaceContainer);
  hPrimaryContainer=CreateSolidBrush(primaryContainer);hTrack=CreateSolidBrush(surfaceContainerHigh);
  hOutline=CreatePen(PS_SOLID,1,outlineVariant);
 }
}theme;
static NOTIFYICONDATAW g_nid={};
static void TrayInit(HWND h){
 g_nid.cbSize=sizeof(g_nid);g_nid.hWnd=h;g_nid.uID=1;g_nid.uFlags=NIF_ICON|NIF_MESSAGE|NIF_TIP;
 g_nid.uCallbackMessage=WM_TRAY;
 g_nid.hIcon=(HICON)LoadImageW(GetModuleHandleW(0),MAKEINTRESOURCEW(1),IMAGE_ICON,16,16,LR_DEFAULTCOLOR);
 wcscpy_s(g_nid.szTip,L"Здоровье диска");Shell_NotifyIconW(NIM_ADD,&g_nid);}
static void TrayMenu(HWND h){
 POINT p;GetCursorPos(&p);
 HMENU m=CreatePopupMenu();
 AppendMenuW(m,MF_STRING,ID_OPEN,L"Открыть");
 AppendMenuW(m,MF_STRING,ID_REFRESH,L"Обновить SMART");
 AppendMenuW(m,MF_SEPARATOR,0,0);
 AppendMenuW(m,MF_STRING,ID_EXIT,L"Выход");
 SetForegroundWindow(h);
 TrackPopupMenu(m,TPM_RIGHTBUTTON,p.x,p.y,0,h,0);
 DestroyMenu(m);}
struct Dib{HBITMAP bm=0;int w=0,h=0;};
static HICON g_icSsd=0,g_icHeart=0;
static HICON g_icLeft=0,g_icRight=0,g_icSummer=0,g_icMoon=0,g_icSync=0;
static Dib bmpLeft,bmpRight,g_dSummer,bmpMoon,bmpSync;
static HICON LoadDibIcon(int resid){
 HMODULE mod=GetModuleHandleW(0);
 HRSRC hr=FindResourceW(mod,MAKEINTRESOURCEW(resid),RT_RCDATA);
 if(!hr)return 0;
 DWORD sz=SizeofResource(mod,hr);
 void* p=LockResource(LoadResource(mod,hr));
 if(!p||sz<40)return 0;
 BITMAPINFOHEADER* bh=(BITMAPINFOHEADER*)p;
 if(bh->biSize!=40||bh->biWidth<=0||bh->biHeight<=0||bh->biBitCount!=32)return 0;
 int w=bh->biWidth,h=bh->biHeight;
 DWORD need=40+(DWORD)w*4*h;
 if(sz<need)return 0;
 BITMAPINFO bi={};bi.bmiHeader.biSize=40;bi.bmiHeader.biWidth=w;bi.bmiHeader.biHeight=h;
 bi.bmiHeader.biPlanes=1;bi.bmiHeader.biBitCount=32;bi.bmiHeader.biCompression=BI_RGB;
 void* bits=0;
 HBITMAP bm=CreateDIBSection(0,&bi,DIB_RGB_COLORS,&bits,0,0);
 if(!bm)return 0;
 BYTE* src=(BYTE*)p+40;
 BYTE* dst=(BYTE*)bits;
 for(int y=0;y<h;y++)
  memcpy(dst+(h-1-y)*w*4,src+y*w*4,(size_t)w*4);
 ICONINFO ii={};ii.fIcon=TRUE;ii.hbmColor=bm;
 ii.hbmMask=CreateBitmap(w,h,1,1,0);
 HICON ic=CreateIconIndirect(&ii);
 DeleteObject(ii.hbmMask);DeleteObject(bm);
 return ic;
}
static void DrawIconFit(HDC dc,HICON ic,int x,int y,int size){
 if(!ic)return;
 DrawIconEx(dc,x,y,ic,size,size,0,0,DI_NORMAL);
}
static Dib LoadDib(int resid){
 Dib d;
 HMODULE mod=GetModuleHandleW(0);
 HRSRC hr=FindResourceW(mod,MAKEINTRESOURCEW(resid),RT_RCDATA);
 if(!hr)return d;
 DWORD sz=SizeofResource(mod,hr);
 void* p=LockResource(LoadResource(mod,hr));
 if(!p||sz<40)return d;
 BITMAPINFOHEADER* bh=(BITMAPINFOHEADER*)p;
 if(bh->biSize!=40||bh->biWidth<=0||bh->biHeight<=0||bh->biBitCount!=32)return d;
 d.w=bh->biWidth;d.h=bh->biHeight;
 BITMAPINFO bi={};bi.bmiHeader.biSize=40;bi.bmiHeader.biWidth=d.w;bi.bmiHeader.biHeight=d.h;
 bi.bmiHeader.biPlanes=1;bi.bmiHeader.biBitCount=32;bi.bmiHeader.biCompression=BI_RGB;
 void* bits=0;
 d.bm=CreateDIBSection(0,&bi,DIB_RGB_COLORS,&bits,0,0);
 if(!d.bm){d.w=d.h=0;return d;}
 memcpy(bits,(BYTE*)p+40,(size_t)d.w*4*d.h); // already bottom-up, premultiplied
 return d;
}
static Dib TintBitmap(const Dib& s,COLORREF c){
 Dib d;if(!s.bm)return d;
 d.w=s.w;d.h=s.h;
 BITMAPINFO bi={};bi.bmiHeader.biSize=40;bi.bmiHeader.biWidth=d.w;bi.bmiHeader.biHeight=d.h;
 bi.bmiHeader.biPlanes=1;bi.bmiHeader.biBitCount=32;bi.bmiHeader.biCompression=BI_RGB;
 void* bits=0;d.bm=CreateDIBSection(0,&bi,DIB_RGB_COLORS,&bits,0,0);
 if(!d.bm){d.w=d.h=0;return d;}
 HDC src=CreateCompatibleDC(0);HGDIOBJ o=SelectObject(src,s.bm);
 std::vector<BYTE> px((size_t)d.w*4*d.h);
 GetDIBits(src,s.bm,0,d.h,px.data(),&bi,DIB_RGB_COLORS);
 SelectObject(src,o);DeleteDC(src);
 BYTE r=GetRValue(c),g=GetGValue(c),b=GetBValue(c);
 for(size_t i=0;i<px.size();i+=4){
  BYTE a=px[i+3];
  if(!a){px[i]=px[i+1]=px[i+2]=0;continue;}
  px[i]=(BYTE)(b*a/255);px[i+1]=(BYTE)(g*a/255);px[i+2]=(BYTE)(r*a/255); // premultiplied
 }
 memcpy(bits,px.data(),px.size());
 return d;
}
static Dib g_tLeft,g_tRight,g_tSummer,g_tMoon,g_tSync;
static void RefreshIcons(){
 const Dib* s[5]={&bmpLeft,&bmpRight,&g_dSummer,&bmpMoon,&bmpSync};
 Dib* t[5]={&g_tLeft,&g_tRight,&g_tSummer,&g_tMoon,&g_tSync};
 for(int i=0;i<5;i++){if(t[i]->bm){DeleteObject(t[i]->bm);t[i]->bm=0;}*t[i]=TintBitmap(*s[i],theme.onSurfaceVariant);}
}
static void DrawDib(HDC dc,const Dib& d,int x,int y,int size){
 if(!d.bm)return;
 HDC src=CreateCompatibleDC(dc);
 HGDIOBJ old=SelectObject(src,d.bm);
 BLENDFUNCTION bf={};bf.BlendOp=AC_SRC_OVER;bf.BlendFlags=0;bf.SourceConstantAlpha=255;bf.AlphaFormat=AC_SRC_ALPHA;
 AlphaBlend(dc,x,y,size,size,src,0,0,d.w,d.h,bf);
 SelectObject(src,old);DeleteDC(src);
}
static std::wstring g_upd=L"Проверить обновление";
static void CheckUpdate(){
 EnterCriticalSection(&g_dataCS);g_upd=L"Проверка…";LeaveCriticalSection(&g_dataCS);if(mainWindow)InvalidateRect(mainWindow,0,TRUE);
 std::wstring result=L"Нет релиза";
 HINTERNET sess=WinHttpOpen(L"HealthDiskWin/1.0",WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,WINHTTP_NO_PROXY_NAME,WINHTTP_NO_PROXY_BYPASS,0);
 if(sess){
  WinHttpSetTimeouts(sess,5000,5000,5000,5000);
  HINTERNET conn=WinHttpConnect(sess,L"api.github.com",INTERNET_DEFAULT_HTTPS_PORT,0);
  if(conn){
   HINTERNET req=WinHttpOpenRequest(conn,L"GET",L"/repos/miiko3/health-disk-win/releases/latest",0,WINHTTP_NO_REFERER,WINHTTP_DEFAULT_ACCEPT_TYPES,WINHTTP_FLAG_SECURE);
   if(req){
    if(WinHttpSendRequest(req,WINHTTP_NO_ADDITIONAL_HEADERS,0,WINHTTP_NO_REQUEST_DATA,0,0,0)){
     if(WinHttpReceiveResponse(req,0)){
      char buf[16384];DWORD got=0,total=0;std::string body;
      while(WinHttpReadData(req,buf,sizeof(buf),&got)&&got&&total<sizeof(buf)*2){body.append(buf,got);total+=got;}
      std::string needle="\"tag_name\":\"";
      size_t p=body.find(needle);
      if(p!=std::string::npos){p+=needle.size();size_t e=body.find('"',p);
       if(e!=std::string::npos){std::string tag=body.substr(p,e-p);
        result=std::wstring(L"Доступна версия ")+A2W(tag.c_str());}}
      else result=L"Нет релиза";
     }else result=L"Нет сети";
    }else result=L"Нет сети";
    WinHttpCloseHandle(req);
   }else result=L"Нет сети";
   WinHttpCloseHandle(conn);
  }else result=L"Нет сети";
  WinHttpCloseHandle(sess);
 }else result=L"Нет сети";
 EnterCriticalSection(&g_dataCS);g_upd=result;LeaveCriticalSection(&g_dataCS);if(mainWindow)PostMessageW(mainWindow,WM_SMART_DONE,0,0);
}
static void Label(HDC dc,int x,int y,const std::wstring& t,int sz,bool bold,COLORREF c){
 HFONT f=CreateFontW(sz,0,0,0,bold?FW_BOLD:FW_NORMAL,0,0,0,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,DEFAULT_QUALITY,DEFAULT_PITCH,L"Segoe UI");
 HFONT o=(HFONT)SelectObject(dc,f);SetBkMode(dc,TRANSPARENT);SetTextColor(dc,c);TextOutW(dc,x,y,t.c_str(),(int)t.size());SelectObject(dc,o);DeleteObject(f);}
static std::wstring Bytes(unsigned long long b){const wchar_t* u[]={L"Б",L"КБ",L"МБ",L"ГБ",L"ТБ"};int i=0;double v=(double)b;while(v>=1024&&i<4){v/=1024;i++;}return Fmt(L"%.0f %s",v,u[i]);}
static void RoundedBox(HDC dc,int x,int y,int w,int h,int r,COLORREF col,bool border=false){
 HBRUSH br=CreateSolidBrush(col);HBRUSH old=(HBRUSH)SelectObject(dc,br);
 HPEN nopen=CreatePen(PS_NULL,0,0);HPEN po=(HPEN)SelectObject(dc,nopen);
 RoundRect(dc,x,y,x+w,y+h,r,r);
 SelectObject(dc,po);DeleteObject(nopen);SelectObject(dc,old);DeleteObject(br);
 if(border){HPEN op=(HPEN)SelectObject(dc,theme.hOutline);HBRUSH nb=(HBRUSH)SelectObject(dc,GetStockObject(NULL_BRUSH));
  RoundRect(dc,x,y,x+w,y+h,r,r);SelectObject(dc,nb);SelectObject(dc,op);}
}
static void NavIcon(HDC dc,int x,int y,int size,bool right){
 DrawDib(dc,right?g_tRight:g_tLeft,x,y,size);
}
static void ThemeIcon(HDC dc,int x,int y,int size,bool dark){
 DrawDib(dc,dark?g_tMoon:g_tSummer,x,y,size);
}
static void Chip(HDC dc,int x,int y,int w,int h,const std::wstring& text,COLORREF bg,COLORREF fg){
 RoundedBox(dc,x,y,w,h,h/2,bg);
 HFONT f=CreateFontW(16,0,0,0,FW_BOLD,0,0,0,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,DEFAULT_QUALITY,DEFAULT_PITCH,L"Segoe UI");
 HFONT o=(HFONT)SelectObject(dc,f);SetBkMode(dc,TRANSPARENT);SetTextColor(dc,fg);
 TEXTMETRICW tm;GetTextMetricsW(dc,&tm);SIZE ts={};GetTextExtentPoint32W(dc,text.c_str(),(int)text.size(),&ts);
 TextOutW(dc,x+(w-ts.cx)/2,y+(h-tm.tmHeight)/2,text.c_str(),(int)text.size());
 SelectObject(dc,o);DeleteObject(f);
}
static void Ring(HDC dc,int cx,int cy,int r,double f,COLORREF col){
 HPEN np=CreatePen(PS_NULL,0,0),nop=(HPEN)SelectObject(dc,np);
 HBRUSH fb=CreateSolidBrush(theme.surface),fob=(HBRUSH)SelectObject(dc,fb);
 Ellipse(dc,cx-r,cy-r,cx+r,cy+r);
 SelectObject(dc,fob);DeleteObject(fb);SelectObject(dc,nop);DeleteObject(np);
 HBRUSH nb=(HBRUSH)SelectObject(dc,GetStockObject(NULL_BRUSH));
 HPEN bg=CreatePen(PS_SOLID,4,theme.surfaceContainerHigh),old=(HPEN)SelectObject(dc,bg);
 Ellipse(dc,cx-r,cy-r,cx+r,cy+r);
 if(f>0.001){HPEN pn=CreatePen(PS_SOLID,4,col);SelectObject(dc,pn);
  Arc(dc,cx-r,cy-r,cx+r,cy+r,cx,cy-r-1,cx+(int)(r*cos(6.283185*f-1.5708)),cy+(int)(r*sin(6.283185*f-1.5708)));
  SelectObject(dc,pn);DeleteObject(pn);}
 SelectObject(dc,nb);SelectObject(dc,old);DeleteObject(bg);
}
static void LabelC(HDC dc,int cx,int cy,const std::wstring& t,int sz,bool bold,COLORREF c){
 HFONT f=CreateFontW(sz,0,0,0,bold?FW_BOLD:FW_NORMAL,0,0,0,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,DEFAULT_QUALITY,DEFAULT_PITCH,L"Segoe UI");
 HFONT o=(HFONT)SelectObject(dc,f);SetBkMode(dc,TRANSPARENT);SetTextColor(dc,c);
 TEXTMETRICW tm;GetTextMetricsW(dc,&tm);SIZE ts={};GetTextExtentPoint32W(dc,t.c_str(),(int)t.size(),&ts);
 TextOutW(dc,cx-ts.cx/2,cy-tm.tmHeight/2,t.c_str(),(int)t.size());
 SelectObject(dc,o);DeleteObject(f);
}
struct AttrLayout{int x=0,y=0,cw=0,rows=0,rowH=18,descH=17;};
static AttrLayout attrLayout;
static int maxAttrRows=10; // adjusted at paint time so the button bar is never overlapped
static int AttrRowCount(const std::vector<Attr>& a){int n=(int)a.size();return n<maxAttrRows?n:maxAttrRows;}
static int AttributeRowY(const AttrLayout& L,int i,const std::vector<Attr>& a,const std::vector<int>& expanded){
 int y=L.y+20+i*L.rowH;
 for(size_t k=0;k<expanded.size();k++)if(expanded[k]>=0&&expanded[k]<i&&expanded[k]<(int)a.size()&&!AttrDescFor(a[expanded[k]]).empty())y+=L.descH;
 return y;
}
static int TableEnd(const AttrLayout& L,const std::vector<Attr>& a,const std::vector<int>& expanded){
 return AttributeRowY(L,L.rows,a,expanded);
}
static const int LY_NAME=40,LY_CHIPS=40,LY_DIV=12,LY_WORK=54;
static const int LY_DETAIL=24,LY_DETAIL_LAST=28,LY_WEAR_HDD=52,LY_WEAR_SSD=82;
static const int LY_TABLEDIV=10,LY_TBLHEAD=20,LY_SUMMARY=26;
static int TableTop(const Disk& d){
 int y=34+LY_NAME+LY_CHIPS+LY_DIV+LY_WORK;
 y+=LY_DETAIL*4+LY_DETAIL_LAST;
 y+=d.ssd?LY_WEAR_SSD:LY_WEAR_HDD;
 return d.attrs.empty()?y:y+LY_TABLEDIV;
}
static bool IsExpanded(int i){for(size_t k=0;k<expanded.size();k++)if(expanded[k]==i)return true;return false;}
static void ToggleExpanded(int i){for(size_t k=0;k<expanded.size();k++)if(expanded[k]==i){expanded.erase(expanded.begin()+k);return;}expanded.push_back(i);}
static void DrawAttributes(HDC dc,int x,int y,int cw,const std::vector<Attr>& a,const std::vector<int>& expanded,int* endY=0){
 AttrLayout L;L.x=x;L.y=y;L.cw=cw;L.rows=AttrRowCount(a);attrLayout=L;
 Label(dc,x,y,L"ID",15,true,theme.onSurfaceVariant);
 Label(dc,x+26,y,L"Атрибут",15,true,theme.onSurfaceVariant);
 Label(dc,x+cw-300,y,L"Current",15,true,theme.onSurfaceVariant);
 Label(dc,x+cw-230,y,L"Worst",15,true,theme.onSurfaceVariant);
 Label(dc,x+cw-160,y,L"Thresh",15,true,theme.onSurfaceVariant);
 Label(dc,x+cw-95,y,L"Raw",15,true,theme.onSurfaceVariant);
 for(int i=0;i<L.rows;i++){
  const Attr& t=a[i];
  std::wstring desc=AttrDescFor(t);
  bool open=IsExpanded(i);
  int ry=AttributeRowY(L,i,a,expanded);
  Label(dc,x,ry,t.id>=0?Fmt(L"%02X",t.id):L"—",15,false,theme.onSurface);
  if(!desc.empty())Label(dc,x+26,ry,open?L"▾":L"▸",15,true,theme.primary);
  Label(dc,x+50,ry,t.name,15,false,theme.onSurface);
  Label(dc,x+cw-300,ry,t.current>=0?Fmt(L"%d",t.current):L"н/д",15,false,theme.onSurface);
  Label(dc,x+cw-230,ry,t.worst>=0?Fmt(L"%d",t.worst):L"н/д",15,false,theme.onSurface);
  Label(dc,x+cw-160,ry,t.thresh>=0?Fmt(L"%d",t.thresh):L"н/д",15,false,theme.onSurface);
  Label(dc,x+cw-95,ry,Fmt(L"%llu",t.raw),15,false,theme.onSurface);
  if(open&&!desc.empty()){
   HFONT f=CreateFontW(14,0,0,0,FW_NORMAL,0,0,0,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,DEFAULT_QUALITY,DEFAULT_PITCH,L"Segoe UI");
   HFONT o=(HFONT)SelectObject(dc,f);SetBkMode(dc,TRANSPARENT);SetTextColor(dc,theme.onSurfaceVariant);
   RECT box={x+50,ry+L.rowH-1,x+L.cw-110,ry+L.rowH-1+L.descH};
   DrawTextW(dc,desc.c_str(),(int)desc.size(),&box,DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS|DT_NOPREFIX);
   SelectObject(dc,o);DeleteObject(f);
  }
 }
 int end=TableEnd(L,a,expanded);
 if(a.size()>maxAttrRows)Label(dc,x,end,Fmt(L"показаны первые %d из %d атрибутов",maxAttrRows,(int)a.size()),15,false,theme.onSurfaceVariant);
 if(endY)*endY=end+(a.size()>maxAttrRows?L.rowH:0);
}
static void Paint(HDC dc,RECT rc){
 FillRect(dc,&rc,theme.hSurface);
 int W=rc.right-rc.left,H=rc.bottom-rc.top;
 EnterCriticalSection(&g_dataCS);
 if(disks.empty()){LeaveCriticalSection(&g_dataCS);Label(dc,40,40,L"Диски не найдены",17,false,theme.onSurfaceVariant);return;}
 Disk d=disks[currentDisk];size_t cur=currentDisk,ndisks=disks.size();std::wstring upd=g_upd;
 LeaveCriticalSection(&g_dataCS);
 int rowY=H-52,btnH=40,navW=48;
 int tx=W-16-navW,nx2=tx-12-navW,nx1=nx2-12-navW;
 RoundedBox(dc,16,rowY,270,btnH,12,theme.surfaceContainerHigh,true);
 DrawDib(dc,g_tSync,30,rowY+10,20);
 Label(dc,60,rowY+9,upd,18,true,theme.onSurface);
 RoundedBox(dc,nx1,rowY,navW,btnH,12,theme.surfaceContainerHigh,true);
 RoundedBox(dc,nx2,rowY,navW,btnH,12,theme.surfaceContainerHigh,true);
 RoundedBox(dc,tx,rowY,navW,btnH,12,theme.surfaceContainerHigh,true);
 DrawDib(dc,g_tLeft,nx1+12,rowY+8,24);
 DrawDib(dc,g_tRight,nx2+12,rowY+8,24);
 ThemeIcon(dc,tx+10,rowY+6,28,theme.dark);
 std::wstring cnt=Fmt(L"%llu / %llu",(unsigned long long)(cur+1),(unsigned long long)ndisks);
 HFONT cf=CreateFontW(16,0,0,0,FW_BOLD,0,0,0,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,DEFAULT_QUALITY,DEFAULT_PITCH,L"Segoe UI");
 HFONT co=(HFONT)SelectObject(dc,cf);SIZE cs={};GetTextExtentPoint32W(dc,cnt.c_str(),(int)cnt.size(),&cs);SelectObject(dc,co);DeleteObject(cf);
 Label(dc,nx1-cs.cx-14,rowY+10,cnt,16,true,theme.onSurfaceVariant);
 int cardTop=16,cardLeft=16,cardRight=W-16;
 int tblTop=TableTop(d);
 maxAttrRows=10;
 for(;;){
  AttrLayout pr;pr.y=tblTop;pr.rows=AttrRowCount(d.attrs);
  int e=d.attrs.empty()?tblTop:TableEnd(pr,d.attrs,expanded)+(d.attrs.size()>maxAttrRows?pr.rowH:0);
  if(e+LY_SUMMARY+34+12<=rowY-12||maxAttrRows<=3)break;
  maxAttrRows--;
 }
 AttrLayout probe;probe.y=tblTop;probe.rows=AttrRowCount(d.attrs);
 int probeEnd=d.attrs.empty()?tblTop:TableEnd(probe,d.attrs,expanded)+(d.attrs.size()>maxAttrRows?probe.rowH:0);
 int contentEnd=probeEnd+LY_SUMMARY+34;
 int cardBottom=rowY-12;if(cardBottom>contentEnd+8)cardBottom=contentEnd+8;
 RoundedBox(dc,cardLeft,cardTop,cardRight-cardLeft,cardBottom-cardTop,16,theme.surfaceContainer);
 int x=cardLeft+20,y=cardTop+18,cw=cardRight-cardLeft-40;
 Label(dc,x,y+8,d.name,22,true,theme.onSurface);y+=LY_NAME;
 Chip(dc,x,y,64,32,d.ssd?L"SSD":(d.hdd?L"HDD":L"Н/Д"),theme.primaryContainer,theme.onPrimaryContainer);
 Chip(dc,x+72,y,100,32,Bytes(d.bytes),theme.surface,theme.onSurfaceVariant);
 Chip(dc,x+180,y,64,32,d.smartOk?L"OK":L"Н/Д",d.smartOk?theme.good:theme.warn,RGB(255,255,255));
 y+=LY_CHIPS;
 HBRUSH ov=CreateSolidBrush(theme.outlineVariant);RECT div={x,y,x+cw,y+1};FillRect(dc,&div,ov);DeleteObject(ov);y+=LY_DIV;
 Label(dc,x,y,L"Время работы",18,false,theme.onSurfaceVariant);
 Label(dc,x,y+28,d.hours?Fmt(L"%llu ч  (≈ %.1f лет работы)",d.hours,d.hours/8760.0):L"нет данных",28,true,theme.primary);
 y+=LY_WORK;
 Label(dc,x,y,L"Серийный номер",18,false,theme.onSurfaceVariant);
 Label(dc,x+190,y,d.serial.empty()?L"—":d.serial,18,false,theme.onSurface);y+=LY_DETAIL;
 Label(dc,x,y,L"Прошивка",18,false,theme.onSurfaceVariant);
 Label(dc,x+190,y,d.firmware.empty()?L"—":d.firmware,18,false,theme.onSurface);y+=LY_DETAIL;
 Label(dc,x,y,L"Интерфейс",18,false,theme.onSurfaceVariant);
 Label(dc,x+190,y,d.proto.empty()?L"—":d.proto,18,false,theme.onSurface);y+=LY_DETAIL;
 Label(dc,x,y,L"Температура",18,false,theme.onSurfaceVariant);
 Label(dc,x+190,y,d.temp?Fmt(L"%lld °C",d.temp):L"—",18,false,theme.onSurface);y+=LY_DETAIL;
 Label(dc,x,y,L"Число включений",18,false,theme.onSurfaceVariant);
 Label(dc,x+190,y,d.cycles>=0?Fmt(L"%lld",d.cycles):L"—",18,false,theme.onSurface);y+=LY_DETAIL_LAST;
 if(d.ssd&&d.used>=0){
  Ring(dc,x+28,y+28,26,d.used,theme.primary);
  LabelC(dc,x+28,y+28,Fmt(L"%.0f%%",d.used*100),15,true,theme.onSurface);
  Label(dc,x+68,y+17,L"Ресурс записи",18,false,theme.onSurfaceVariant);y+=64;
  if(d.hours&&d.used>0.001){double yr=((1-d.used)/d.used)*(d.hours/8760.0);
   Label(dc,x,y,Fmt(L"Рекомендуемая замена: через %.1f лет (оценка по износу)",yr).c_str(),18,false,yr<1?theme.warn:theme.onSurfaceVariant);}
  y+=LY_WEAR_SSD-64;
 }else if(d.ssd){
  Label(dc,x,y,L"Ресурс записи: диск не сообщает износ",18,false,theme.onSurfaceVariant);y+=30;
 }else{
  Label(dc,x,y,L"Ресурс записи: неприменимо (HDD)",18,false,theme.onSurfaceVariant);y+=28;
  bool bad=(d.realloc||d.reallEv||d.pending||d.uncorrect||d.crc);
  HPEN np=CreatePen(PS_NULL,0,0),op=(HPEN)SelectObject(dc,np);
  HBRUSH hb=CreateSolidBrush(bad?theme.bad:theme.good),ob=(HBRUSH)SelectObject(dc,hb);
  Ellipse(dc,x,y+6,x+15,y+21);SelectObject(dc,ob);DeleteObject(hb);SelectObject(dc,op);DeleteObject(np);
  Label(dc,x+24,y,Fmt(L"SMART атрибуты: %d  (%s)",(int)d.attrs.size(),bad?L"есть отклонения":L"все в норме"),18,false,bad?theme.bad:theme.good);
  y+=LY_WEAR_HDD-28;
 }
 int tableBottom=y;
 if(!d.attrs.empty()){
  HBRUSH ov2=CreateSolidBrush(theme.outlineVariant);RECT dv={x,y,x+cw,y+1};FillRect(dc,&dv,ov2);DeleteObject(ov2);y+=LY_TABLEDIV;
  DrawAttributes(dc,x,y,cw,d.attrs,expanded,&tableBottom);
 }
 y=tableBottom+8;
 HBRUSH ov3=CreateSolidBrush(theme.outlineVariant);RECT dv3={x,y,x+cw,y+1};FillRect(dc,&dv3,ov3);DeleteObject(ov3);
 Label(dc,x,y+8,L"Сводка",16,true,theme.onSurfaceVariant);
 Label(dc,x+72,y+8,DiskSummary(d),16,false,theme.onSurface);
}
static LRESULT CALLBACK WndProc(HWND h,UINT m,WPARAM w,LPARAM l){
 switch(m){
 case WM_CREATE:{
  mainWindow=h; // set before spawning worker threads
  HMODULE user=LoadLibraryW(L"user32.dll");if(user){typedef BOOL(WINAPI*SAW)(DWORD);SAW sa=(SAW)GetProcAddress(user,"SetProcessDpiAwareness");if(sa)sa(2);FreeLibrary(user);}
  TrayInit(h);
  SpawnThread((LPTHREAD_START_ROUTINE)DoEnumerate);
  return 0;}
 case WM_SMART_DONE:InvalidateRect(h,0,TRUE);return 0;
 case WM_TRAY:{if(LOWORD(l)==WM_RBUTTONDOWN)TrayMenu(h);
  if(LOWORD(l)==WM_LBUTTONDBLCLK){ShowWindow(h,SW_SHOW);SetForegroundWindow(h);}return 0;}
 case WM_PAINT:{PAINTSTRUCT ps;HDC dc=BeginPaint(h,&ps);Paint(dc,ps.rcPaint);EndPaint(h,&ps);return 0;}
 case WM_LBUTTONDOWN:{int x=GET_X_LPARAM(l),y=GET_Y_LPARAM(l);RECT rc;GetClientRect(h,&rc);
  int rowY=rc.bottom-52,btnH=40,navW=48;
  int tx=rc.right-16-navW,nx2=tx-12-navW,nx1=nx2-12-navW;
  if(y>=rowY&&y<=rowY+btnH){
   if(x>=tx&&x<=tx+navW){theme.Set(!theme.dark);RefreshIcons();InvalidateRect(h,0,TRUE);return 0;}
   if(x>=nx1&&x<=nx1+navW){PrevDisk();InvalidateRect(h,0,TRUE);return 0;}
   if(x>=nx2&&x<=nx2+navW){NextDisk();InvalidateRect(h,0,TRUE);return 0;}
   if(x>=16&&x<=286){SpawnThread((LPTHREAD_START_ROUTINE)CheckUpdate);return 0;}
  }
  if(!disks.empty()){
   EnterCriticalSection(&g_dataCS);Disk dd=disks[currentDisk];LeaveCriticalSection(&g_dataCS);
   const AttrLayout& L=attrLayout;
   if(L.rows>0&&y>=L.y&&y<L.y+22+L.rows*(L.rowH+L.descH)){
    for(int i=0;i<L.rows;i++){
     int ry=AttributeRowY(L,i,dd.attrs,expanded);
     if(y>=ry&&y<ry+L.rowH&&x>=L.x+22&&x<L.x+L.cw-320){
      if(!AttrDescFor(dd.attrs[i]).empty()){ToggleExpanded(i);InvalidateRect(h,0,TRUE);}
      return 0;
     }
    }
   }
  }
  return 0;} case WM_KEYDOWN:{if(w==VK_LEFT){PrevDisk();InvalidateRect(h,0,TRUE);}
  else if(w==VK_RIGHT){NextDisk();InvalidateRect(h,0,TRUE);}return 0;}
 case WM_COMMAND:{int id=LOWORD(w);
  if(id==ID_PREV)PrevDisk();
  else if(id==ID_NEXT)NextDisk();
  else if(id==ID_REFRESH||id==ID_OPEN){if(id==ID_OPEN){ShowWindow(h,SW_SHOW);SetForegroundWindow(h);}SpawnThread((LPTHREAD_START_ROUTINE)DoEnumerate);}
  else if(id==ID_UPDATE){SpawnThread((LPTHREAD_START_ROUTINE)CheckUpdate);}
  else if(id==ID_EXIT){Shell_NotifyIconW(NIM_DELETE,&g_nid);ExitProcess(0);}
  InvalidateRect(h,0,TRUE);return 0;}
 case WM_CLOSE:{ShowWindow(h,SW_HIDE);return 0;} // hide to tray instead of exit
 }
 return DefWindowProcW(h,m,w,l);
}
int WINAPI wWinMain(HINSTANCE inst,HINSTANCE,PWSTR,int show){
 InitializeCriticalSection(&g_dataCS);
 InitCommonControls();
 theme.Set(false);
 g_icSsd=LoadDibIcon(301);g_icHeart=LoadDibIcon(302);
 g_icLeft=LoadDibIcon(311);g_icRight=LoadDibIcon(312);g_icSummer=LoadDibIcon(313);g_icMoon=LoadDibIcon(314);g_icSync=LoadDibIcon(315);
 bmpLeft=LoadDib(311);bmpRight=LoadDib(312);g_dSummer=LoadDib(313);bmpMoon=LoadDib(314);bmpSync=LoadDib(315);
 RefreshIcons();
 if(!IsAdmin()){wchar_t p[MAX_PATH];GetModuleFileNameW(0,p,MAX_PATH);SHELLEXECUTEINFOW si={};si.cbSize=sizeof(si);si.lpVerb=L"runas";si.lpFile=p;si.nShow=SW_SHOWNORMAL;if(ShellExecuteExW(&si))return 0;}
 WNDCLASSEXW wc={};wc.cbSize=sizeof(wc);wc.lpszClassName=L"HealthDiskWinClass";wc.lpfnWndProc=WndProc;wc.hInstance=inst;wc.hCursor=LoadCursor(0,IDC_ARROW);
 wc.hIcon=(HICON)LoadImageW(inst,MAKEINTRESOURCEW(1),IMAGE_ICON,32,32,LR_DEFAULTCOLOR);
 RegisterClassExW(&wc);
 HWND h=CreateWindowExW(0,L"HealthDiskWinClass",L"Здоровье диска",WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX,CW_USEDEFAULT,CW_USEDEFAULT,700,820,0,0,inst,0);
 if(!h)return 1;mainWindow=h;ShowWindow(h,show);UpdateWindow(h);
 MSG msg;while(GetMessageW(&msg,0,0,0)){TranslateMessage(&msg);DispatchMessageW(&msg);}
 Shell_NotifyIconW(NIM_DELETE,&g_nid);DeleteCriticalSection(&g_dataCS);return 0;
}
