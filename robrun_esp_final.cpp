// lang: C++17, file: robrun_esp_final.cpp, target: Windows 11, MSVC
// base: GameAssembly.dll + UnityPlayer.dll, IL2CPP v39, preferredBase 0x180000000
// OFFSETS CONFIRMÉS depuis dump2.json — re-pinner après chaque patch
// ViewMatrix : Camera native [+0x70], 64 bytes, confirmé UnityPlayer.dll RVA 0x76c02

#include "km_bridge.h"
#include <windows.h>
#include <psapi.h>
#include <tlhelp32.h>
#include <d3d11.h>
#include <dxgi.h>
#include <string>
#include <vector>
#include <cmath>
#include <winternl.h>
#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "ntdll.lib")

// ─── OFFSETS CONFIRMÉS dump2.json ─────────────────────────────────────────────

namespace OFF {
    constexpr uintptr_t BattleModel_BattleEntitiesModel = 0x90;
    constexpr uintptr_t BEM_Player       = 0xd0;
    constexpr uintptr_t BEM_EntityModels = 0xe0;
    constexpr uintptr_t BEM_SelfPlot     = 0xd8;
    constexpr uintptr_t PEM_ClientModel  = 0x18;
    constexpr uintptr_t PEM_ServerModel  = 0x20;
    constexpr uintptr_t PEM_PublicId     = 0x28;
    constexpr uintptr_t BCEM_Slots       = 0x10;
    constexpr uintptr_t BCEM_ClientModel = 0x18;
    constexpr uintptr_t BCEM_ServerModel = 0x20;
    constexpr uintptr_t BCEM_SimModel    = 0x28;
    constexpr uintptr_t BCM_PrivateModel = 0x10;
    constexpr uintptr_t BCM_Transform    = 0x18;
    constexpr uintptr_t BCM_IsDead       = 0x38;
    constexpr uintptr_t BCM_Role         = 0x60;
    constexpr uintptr_t BCM_Id           = 0x68;
    constexpr uintptr_t IPrim_Value      = 0x10;
    constexpr uintptr_t BCP_Health       = 0x10;
    constexpr uintptr_t HM_HealthData    = 0x10;
    constexpr uintptr_t HM_IsDead_field  = 0x18;
    constexpr uintptr_t HM_MaxAmount     = 0x28;
    constexpr uintptr_t HM_CritHealth    = 0x2c;
    constexpr uintptr_t IPrimData_Int    = 0x10;
    constexpr uintptr_t CCM_SetMovement  = 0x28;
    constexpr uintptr_t SMM_X            = 0x10;
    constexpr uintptr_t SMM_Y            = 0x14;
    constexpr uintptr_t SMM_Z            = 0x18;
    constexpr uintptr_t SlotM_Data       = 0x18;
    constexpr uintptr_t SlotD_Nickname   = 0x10;
    constexpr uintptr_t SlotD_ClanTag    = 0x18;
    constexpr uintptr_t RODICT_Inner     = 0x10;
    constexpr uintptr_t DICT_Buckets     = 0x10;
    constexpr uintptr_t DICT_Entries     = 0x18;
    constexpr uintptr_t DICT_Count       = 0x20;
    constexpr uintptr_t DICT_EntryStride = 0x18;
    constexpr uintptr_t DICT_EntryKey    = 0x08;
    constexpr uintptr_t DICT_EntryValue  = 0x10;
    constexpr uintptr_t DICT_EntryHash   = 0x00;
    constexpr uintptr_t Camera_ViewMatrix = 0x70;
}

// ─── RVA CONFIRMÉS ─────────────────────────────────────────────────────────────

namespace RVA {
    // GameAssembly.dll
    constexpr uintptr_t BEM_GetEntityModelsValues = 0x9160d0;
    constexpr uintptr_t BEM_GetItem               = 0x916130;
    constexpr uintptr_t BEM_TryGetValue           = 0x915ab0;
    constexpr uintptr_t BCEM_GetSlotModel         = 0xcb2520;
    constexpr uintptr_t SlotM_GetNickname         = 0x49dbdf0;
    constexpr uintptr_t SlotM_GetClanTag          = 0x49dbc50;
    // GameAssembly.dll — table IL2CPP
    constexpr uintptr_t IL2CPP_TypeTable          = 0x86D94D0; // *(base + rva) = table ptr
    constexpr uintptr_t IL2CPP_BEM_TableOffset    = 0xAC90;    // index 5522 * 8
    // UnityPlayer.dll
    constexpr uintptr_t UP_CamViewMatrixGetter    = 0x76be0;
    constexpr uintptr_t UP_WorldToScreen_Injected = 0x76e20;
    constexpr uintptr_t UP_CamManager            = 0x2230830; // global ptr → CameraManager*
    constexpr uintptr_t UP_ObjectTable           = 0x2230758; // global ptr → Unity object hash table
    // CameraManager layout
    // [+0x10] = arr1 ptr (uint32_t ids)
    // [+0x20] = arr1 count
    // [+0x38] = arr2 ptr (uint32_t ids)
    // [+0x48] = arr2 count
}

// ─── GLOBALS ───────────────────────────────────────────────────────────────────

static uintptr_t g_gaBase = 0;
static uintptr_t g_upBase = 0;
static HANDLE    g_proc   = nullptr;
static DWORD     g_pid    = 0;

static uintptr_t g_klassAddr_BEM       = 0;
static uintptr_t g_battleEntitiesModel = 0;
static uintptr_t g_localPlayerPtr      = 0;
static uintptr_t g_cameraPtr           = 0;

// ─── HELPERS MÉMOIRE ──────────────────────────────────────────────────────────

template<typename T>
static T rpm(uintptr_t a) {
    T v{};
    if (a > 0x10000)
        KM_Read(a, &v, sizeof(T));
    return v;
}
static uintptr_t rp (uintptr_t a){ return rpm<uintptr_t>(a); }
static float     rpf(uintptr_t a){ return rpm<float>(a);     }
static int32_t   rpi(uintptr_t a){ return rpm<int32_t>(a);   }
static bool      rpb(uintptr_t a){ return rpm<uint8_t>(a)!=0;}

static std::wstring ReadStr(uintptr_t p){
    if(!p) return L"";
    int32_t len=rpi(p+0x10);
    if(len<=0||len>128) return L"";
    std::wstring s(len,L'\0');
    ReadProcessMemory(g_proc,(LPCVOID)(p+0x14),s.data(),len*2,nullptr);
    return s;
}

// ─── PROCESS ──────────────────────────────────────────────────────────────────

static DWORD FindPID(const wchar_t* exe){
    HANDLE snap=CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0);
    PROCESSENTRY32W pe{sizeof(pe)};
    if(Process32FirstW(snap,&pe)) do {
        if(!_wcsicmp(pe.szExeFile,exe)){CloseHandle(snap);return pe.th32ProcessID;}
    } while(Process32NextW(snap,&pe));
    CloseHandle(snap); return 0;
}

static uintptr_t ModBase(DWORD pid, const wchar_t* mod){
    HANDLE proc = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, FALSE, pid);
    if(!proc) return 0;

    PROCESS_BASIC_INFORMATION pbi{};
    if(NtQueryInformationProcess(proc, ProcessBasicInformation, &pbi, sizeof(pbi), nullptr)){
        CloseHandle(proc); return 0;
    }

    // lire PEB
    PEB peb{};
    if(!ReadProcessMemory(proc, pbi.PebBaseAddress, &peb, sizeof(peb), nullptr)){
        CloseHandle(proc); return 0;
    }

    // lire PEB_LDR_DATA
    PEB_LDR_DATA ldr{};
    if(!ReadProcessMemory(proc, peb.Ldr, &ldr, sizeof(ldr), nullptr)){
        CloseHandle(proc); return 0;
    }

    // walker la liste InMemoryOrderModuleList
    uintptr_t head = (uintptr_t)peb.Ldr + offsetof(PEB_LDR_DATA, InMemoryOrderModuleList);
    uintptr_t cur  = (uintptr_t)ldr.InMemoryOrderModuleList.Flink;

    for(int guard = 0; guard < 512 && cur && cur != head; guard++){
        // LDR_DATA_TABLE_ENTRY layout via InMemoryOrderLinks
        // InMemoryOrderLinks est à +0x10 dans LDR_DATA_TABLE_ENTRY
        uint8_t buf[sizeof(LDR_DATA_TABLE_ENTRY) + 16]{};
        if(!ReadProcessMemory(proc, (LPCVOID)(cur - sizeof(LIST_ENTRY)), buf, sizeof(buf), nullptr)) break;

        auto* entry = (LDR_DATA_TABLE_ENTRY*)buf;
        wchar_t name[MAX_PATH]{};
        if(entry->FullDllName.Length && entry->FullDllName.Length < MAX_PATH*2){
            ReadProcessMemory(proc, entry->FullDllName.Buffer, name, entry->FullDllName.Length, nullptr);
            // garder juste le nom de fichier
            wchar_t* slash = wcsrchr(name, L'\\');
            wchar_t* fname = slash ? slash+1 : name;
            if(!_wcsicmp(fname, mod)){
                uintptr_t base = (uintptr_t)entry->DllBase;
                CloseHandle(proc);
                return base;
            }
        }
        uintptr_t next = 0;
        ReadProcessMemory(proc, (LPCVOID)cur, &next, sizeof(next), nullptr);
        cur = next;
    }
    CloseHandle(proc);
    return 0;
}

// ─── SCAN HEAP ────────────────────────────────────────────────────────────────

static uintptr_t FindInstanceByKlass(uintptr_t klassAddr, size_t chunkSz = 0x10000) {
    if(!klassAddr) return 0;
    MEMORY_BASIC_INFORMATION mbi{};
    uintptr_t addr = 0;
    std::vector<uint8_t> buf;

    while(VirtualQueryEx(g_proc,(LPCVOID)addr,&mbi,sizeof(mbi))==sizeof(mbi)){
        addr=(uintptr_t)mbi.BaseAddress+mbi.RegionSize;
        if(mbi.State!=MEM_COMMIT) continue;
        if(!(mbi.Type&MEM_PRIVATE)) continue;
        if(mbi.Protect&(PAGE_GUARD|PAGE_NOACCESS)) continue;
        if(mbi.RegionSize>512*1024*1024) continue;

        size_t regionSize=mbi.RegionSize;
        uintptr_t base=(uintptr_t)mbi.BaseAddress;
        for(size_t off=0;off<regionSize;off+=chunkSz){
            size_t toRead=(std::min)(chunkSz,regionSize-off);
            buf.resize(toRead);
            SIZE_T rd=0;
            if(!ReadProcessMemory(g_proc,(LPCVOID)(base+off),buf.data(),toRead,&rd)||!rd) continue;
            for(size_t i=0;i+8<=rd;i+=8){
                uintptr_t candidate;
                memcpy(&candidate,buf.data()+i,8);
                if(candidate==klassAddr)
                    return base+off+i;
            }
        }
    }
    return 0;
}

// ─── RÉSOLVEUR UNITY OBJECT ID → PTR ──────────────────────────────────────────
// table à UnityPlayer.dll + 0x2230758
// h = uint32(id * 0x9E3779B1), début = entries + 3*(h & mask)*8
// entry : [+0x00]=h&0xFFFFFFFC, [+0x08]=id, [+0x10]=native ptr
// 0xFFFFFFFF dans h = fin

static uintptr_t ResolveUnityObject(uint32_t id) {
    uintptr_t tablePtr = rp(g_upBase + RVA::UP_ObjectTable);
    if(!tablePtr) return 0;
    uintptr_t entries = rp(tablePtr + 0x00);
    uint32_t  mask    = rpm<uint32_t>(tablePtr + 0x08);
    if(!entries || !mask) return 0;

    uint32_t h    = (uint32_t)(id * 0x9E3779B1u);
    uint32_t idx  = h & mask;
    uint32_t step = 0;

    for(int guard=0; guard<512; guard++){
        uintptr_t entry   = entries + (uintptr_t)idx * 0x18;
        uint32_t  entryH  = rpm<uint32_t>(entry + 0x00);
        uint32_t  entryId = rpm<uint32_t>(entry + 0x08);
        uintptr_t entryPtr= rp(entry + 0x10);

        if((entryH & 0xFFFFFFFCu) == 0xFFFFFFFCu) return 0; // fin table
        if((entryH & 0xFFFFFFFCu) == (h & 0xFFFFFFFCu) && entryId == id)
            return entryPtr;

        step += 8;
        idx = (h + step) & mask;
    }
    return 0;
}

// ─── RÉSOLUTION CAMERA PRINCIPALE ─────────────────────────────────────────────
// manager = *(UnityPlayer.dll + 0x2230830)
// liste1 : [manager+0x10] ptr ids, [manager+0x20] count
// liste2 : [manager+0x38] ptr ids, [manager+0x48] count
// premier ID de la liste peuplée → ResolveUnityObject → Camera native ptr

static uintptr_t GetMainCamera() {
    uintptr_t manager = rp(g_upBase + RVA::UP_CamManager);
    if(!manager) return 0;

    uint32_t count1 = rpm<uint32_t>(manager + 0x20);
    if(count1 > 0){
        uintptr_t arr1 = rp(manager + 0x10);
        if(arr1){
            uint32_t id = rpm<uint32_t>(arr1);
            return ResolveUnityObject(id);
        }
    }

    uint32_t count2 = rpm<uint32_t>(manager + 0x48);
    if(count2 > 0){
        uintptr_t arr2 = rp(manager + 0x38);
        if(arr2){
            uint32_t id = rpm<uint32_t>(arr2);
            return ResolveUnityObject(id);
        }
    }
    return 0;
}

// ─── BEM : résolution dynamique via table IL2CPP ──────────────────────────────
// Il2CppClass* = *(*(GameAssembly.dll + 0x86D94D0) + 0xAC90)

static uintptr_t ResolveBEMKlass() {
    uintptr_t table_ptr = rp(g_gaBase + RVA::IL2CPP_TypeTable);
    if(!table_ptr) return 0;
    return rp(table_ptr + RVA::IL2CPP_BEM_TableOffset);
}

// ─── VIEWMATRIX ───────────────────────────────────────────────────────────────

struct Matrix4x4 { float m[4][4]; };

static Matrix4x4 ReadViewMatrix(uintptr_t cameraNativePtr){
    return rpm<Matrix4x4>(cameraNativePtr + OFF::Camera_ViewMatrix);
}

// ─── WORLD TO SCREEN ──────────────────────────────────────────────────────────

struct Vec3{ float x,y,z; };
struct Vec2{ float x,y; };

static bool W2S(const Vec3& w, Vec2& s, int sw, int sh, const Matrix4x4& vm){
    float x  = vm.m[0][0]*w.x + vm.m[1][0]*w.y + vm.m[2][0]*w.z + vm.m[3][0];
    float y  = vm.m[0][1]*w.x + vm.m[1][1]*w.y + vm.m[2][1]*w.z + vm.m[3][1];
    float z  = vm.m[0][2]*w.x + vm.m[1][2]*w.y + vm.m[2][2]*w.z + vm.m[3][2];
    if(z >= 0.f) return false;
    float invZ = -1.f / z;
    s.x = sw * 0.5f * (1.f + x * invZ);
    s.y = sh * 0.5f * (1.f - y * invZ);
    return s.x>=0.f && s.x<=(float)sw && s.y>=0.f && s.y<=(float)sh;
}

// ─── ENTITÉS ──────────────────────────────────────────────────────────────────

enum class Role : int32_t { Unknown=-1,Settler=0,Citizen=1,Prisoner=2,Robber=3,Cop=4,Clan=5,Hubber=6 };

struct Entity {
    uintptr_t    ptr;
    Vec3         pos;
    float        hpRatio;
    int          hp, hpMax;
    bool         dead;
    Role         role;
    std::wstring nick, clan;
    bool         isLocal;
};

static Vec3 ReadPos(uintptr_t ep){
    uintptr_t cm = rp(ep + OFF::BCEM_ClientModel); if(!cm) return {};
    uintptr_t sm = rp(cm + OFF::CCM_SetMovement);  if(!sm) return {};
    return { rpf(sm+OFF::SMM_X), rpf(sm+OFF::SMM_Y), rpf(sm+OFF::SMM_Z) };
}

static void ReadHP(uintptr_t ep, int& hp, int& hpMax, float& ratio, bool& dead){
    hp=0; hpMax=100; ratio=0.f; dead=false;
    uintptr_t sv = rp(ep+OFF::BCEM_ServerModel); if(!sv) return;
    uintptr_t pm = rp(sv+OFF::BCM_PrivateModel); if(!pm) return;
    uintptr_t hm = rp(pm+OFF::BCP_Health);       if(!hm) return;
    uintptr_t hd = rp(hm+OFF::HM_HealthData);
    if(hd) hp = rpi(hd+OFF::IPrimData_Int);
    hpMax = rpi(hm+OFF::HM_MaxAmount);
    if(hpMax<=0) hpMax=100;
    ratio = (float)hp/(float)hpMax;
    uintptr_t deadPrim = rp(sv+OFF::BCM_IsDead);
    if(deadPrim) dead = rpb(deadPrim+OFF::IPrim_Value);
}

static void ReadName(uintptr_t ep, std::wstring& nick, std::wstring& clan){
    uintptr_t slotM = rp(ep + 0x38); // DÉRIVER RVA 0xcb2520 dans Ghidra si nécessaire
    if(!slotM){ nick=L"???"; return; }
    uintptr_t data = rp(slotM + OFF::SlotM_Data);
    if(!data){ nick=L"???"; return; }
    nick = ReadStr(rp(data + OFF::SlotD_Nickname));
    clan = ReadStr(rp(data + OFF::SlotD_ClanTag));
    if(nick.empty()) nick=L"???";
}

static Role ReadRole(uintptr_t ep){
    uintptr_t sv   = rp(ep+OFF::BCEM_ServerModel);  if(!sv)   return Role::Unknown;
    uintptr_t rptr = rp(sv+OFF::BCM_Role);           if(!rptr) return Role::Unknown;
    uintptr_t desc = rp(rptr+OFF::IPrim_Value);      if(!desc) return Role::Unknown;
    int32_t idx    = rpi(desc + 0x10); // DÉRIVER si nécessaire
    switch(idx){
        case 0: return Role::Settler;
        case 1: return Role::Citizen;
        case 2: return Role::Prisoner;
        case 3: return Role::Robber;
        case 4: return Role::Cop;
        case 5: return Role::Clan;
        default: return Role::Unknown;
    }
}

static std::vector<Entity> CollectEntities(){
    std::vector<Entity> out;
    if(!g_battleEntitiesModel) return out;

    uintptr_t roDict  = rp(g_battleEntitiesModel + OFF::BEM_EntityModels); if(!roDict)  return out;
    uintptr_t dict    = rp(roDict + OFF::RODICT_Inner);                     if(!dict)    return out;
    int32_t   count   = rpi(dict + OFF::DICT_Count);
    if(count<=0 || count>512) return out;
    uintptr_t entries = rp(dict + OFF::DICT_Entries);
    if(!entries) return out;

    uintptr_t base = entries + 0x10;
    for(int i=0;i<count;i++){
        uintptr_t ep   = base + (uintptr_t)i * OFF::DICT_EntryStride;
        int32_t   hash = rpi(ep + OFF::DICT_EntryHash);
        if(hash < 0) continue;
        uintptr_t val  = rp(ep + OFF::DICT_EntryValue);
        if(!val) continue;

        Entity e{};
        e.ptr     = val;
        e.isLocal = (val == g_localPlayerPtr);
        e.pos     = ReadPos(val);
        if(e.pos.x==0.f && e.pos.y==0.f && e.pos.z==0.f) continue;
        ReadHP(val, e.hp, e.hpMax, e.hpRatio, e.dead);
        if(e.dead) continue;
        ReadName(val, e.nick, e.clan);
        e.role = ReadRole(val);
        out.push_back(e);
    }
    return out;
}

// ─── OVERLAY ──────────────────────────────────────────────────────────────────

static HWND               g_hwnd = nullptr;
static ID3D11Device*      g_dev  = nullptr;
static ID3D11DeviceContext* g_ctx = nullptr;
static IDXGISwapChain*    g_swap = nullptr;
static ID3D11RenderTargetView* g_rtv = nullptr;

static HWND MakeOverlay(int w, int h){
    WNDCLASSEXW wc{sizeof(wc)};
    wc.lpfnWndProc   = DefWindowProcW;
    wc.hInstance     = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"RRESP2";
    RegisterClassExW(&wc);
    HWND hw = CreateWindowExW(
        WS_EX_TOPMOST|WS_EX_TRANSPARENT|WS_EX_LAYERED|WS_EX_NOACTIVATE,
        L"RRESP2",L"",WS_POPUP,0,0,w,h,nullptr,nullptr,wc.hInstance,nullptr);
    SetLayeredWindowAttributes(hw,RGB(0,0,0),0,LWA_COLORKEY);
    ShowWindow(hw,SW_SHOW);
    return hw;
}

static bool MakeDX(HWND hw, int w, int h){
    DXGI_SWAP_CHAIN_DESC d{};
    d.BufferCount=1; d.BufferDesc.Width=w; d.BufferDesc.Height=h;
    d.BufferDesc.Format=DXGI_FORMAT_R8G8B8A8_UNORM;
    d.BufferUsage=DXGI_USAGE_RENDER_TARGET_OUTPUT;
    d.OutputWindow=hw; d.SampleDesc.Count=1; d.Windowed=TRUE;
    D3D_FEATURE_LEVEL fl;
    if(FAILED(D3D11CreateDeviceAndSwapChain(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,
        0,nullptr,0,D3D11_SDK_VERSION,&d,&g_swap,&g_dev,&fl,&g_ctx))) return false;
    ID3D11Texture2D* b=nullptr;
    g_swap->GetBuffer(0,__uuidof(ID3D11Texture2D),(void**)&b);
    g_dev->CreateRenderTargetView(b,nullptr,&g_rtv);
    b->Release();
    return true;
}

// ─── RENDU ────────────────────────────────────────────────────────────────────

static COLORREF RCol(Role r){
    switch(r){
        case Role::Cop:      return RGB(80,160,255);
        case Role::Robber:   return RGB(255,60,60);
        case Role::Prisoner: return RGB(255,165,0);
        case Role::Citizen:  return RGB(180,180,180);
        default:             return RGB(255,255,255);
    }
}

static void Txt(HDC dc,int x,int y,const std::wstring& t,COLORREF c,bool b=false){
    HFONT f=CreateFontW(13,0,0,0,b?FW_BOLD:FW_NORMAL,0,0,0,DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,0,L"Consolas");
    SelectObject(dc,f); SetBkMode(dc,TRANSPARENT); SetTextColor(dc,c);
    TextOutW(dc,x,y,t.c_str(),(int)t.size()); DeleteObject(f);
}

static void Box(HDC dc,int x,int y,int w,int h,COLORREF c){
    HPEN p=CreatePen(PS_SOLID,2,c); SelectObject(dc,p);
    SelectObject(dc,GetStockObject(NULL_BRUSH));
    Rectangle(dc,x,y,x+w,y+h); DeleteObject(p);
}

static void Ln(HDC dc,int x1,int y1,int x2,int y2,COLORREF c){
    HPEN p=CreatePen(PS_SOLID,1,c); SelectObject(dc,p);
    MoveToEx(dc,x1,y1,nullptr); LineTo(dc,x2,y2); DeleteObject(p);
}

static void HPBar(HDC dc,int x,int y,int h,float r){
    HPEN bg=CreatePen(PS_SOLID,3,RGB(40,40,40)); SelectObject(dc,bg);
    MoveToEx(dc,x,y,nullptr); LineTo(dc,x,y+h); DeleteObject(bg);
    int f=(int)(h*r);
    if(f>0){
        COLORREF c=r>0.5f?RGB(0,210,0):r>0.25f?RGB(220,180,0):RGB(220,0,0);
        HPEN fg=CreatePen(PS_SOLID,3,c); SelectObject(dc,fg);
        MoveToEx(dc,x,y+h,nullptr); LineTo(dc,x,y+h-f); DeleteObject(fg);
    }
}

static void Draw(int sw,int sh,const std::vector<Entity>& ents,const Matrix4x4& vm){
    HDC dc=GetDC(g_hwnd);
    HBRUSH clr=CreateSolidBrush(RGB(0,0,0));
    RECT rc{0,0,sw,sh}; FillRect(dc,&rc,clr); DeleteObject(clr);

    for(const auto& e:ents){
        Vec2 sc{};
        if(!W2S(e.pos,sc,sw,sh,vm)) continue;
        int sx=(int)sc.x, sy=(int)sc.y;

        COLORREF col=RCol(e.role);
        float dist=sqrtf(e.pos.x*e.pos.x+e.pos.z*e.pos.z);
        float scale=1.f/(std::max)(1.f,dist*0.028f);
        int bh=(std::max)(16,(int)(160.f*scale));
        int bw=bh/2;
        if(bh<6) continue;

        Box(dc,sx-bw/2,sy-bh,bw,bh,col);
        HPBar(dc,sx-bw/2-7,sy-bh,bh,e.hpRatio);

        std::wstring lbl;
        if(!e.clan.empty()) lbl=L"["+e.clan+L"] ";
        lbl+=e.nick;
        switch(e.role){
            case Role::Cop:      lbl+=L" • COP";    break;
            case Role::Robber:   lbl+=L" • ROBBER"; break;
            case Role::Prisoner: lbl+=L" • PRISON"; break;
            default: break;
        }
        wchar_t buf[48];
        swprintf(buf,48,L"  %d/%d  %.0fm",e.hp,e.hpMax,dist);
        lbl+=buf;
        Txt(dc,sx-bw/2,sy-bh-15,lbl,col,true);

        if(!e.isLocal) Ln(dc,sw/2,sh,sx,sy,RGB(255,220,0));
    }
    ReleaseDC(g_hwnd,dc);
}

// ─── MAIN ─────────────────────────────────────────────────────────────────────

int WINAPI WinMain(HINSTANCE,HINSTANCE,LPSTR,int){
    g_pid=FindPID(L"ROB RUN.exe");
    if(!g_pid){ MessageBoxW(nullptr,L"Rob Run introuvable",L"",0); return 1; }

    g_proc=OpenProcess(PROCESS_VM_READ|PROCESS_QUERY_INFORMATION,FALSE,g_pid);
    if(!g_proc){ MessageBoxW(nullptr,L"OpenProcess failed",L"",0); return 1; }

    if(!KM_Init()){ MessageBoxW(nullptr,L"KM_Init failed — lance en admin",L"",0); return 1; }

    if (!KM_AttachProcess(g_pid)) {
    MessageBoxW(nullptr, L"KM attach failed", L"", 0);
    return 1;
}

    g_gaBase=ModBase(g_pid,L"GameAssembly.dll");
    g_upBase=ModBase(g_pid,L"UnityPlayer.dll");
    if(!g_gaBase||!g_upBase){ MessageBoxW(nullptr,L"DLL introuvable",L"",0); return 1; }

    // résolution dynamique BEM klass
    g_klassAddr_BEM = ResolveBEMKlass();

    // scan heap pour l'instance BattleEntitiesModel
    if(g_klassAddr_BEM){
        g_battleEntitiesModel = FindInstanceByKlass(g_klassAddr_BEM);
        if(g_battleEntitiesModel)
            g_localPlayerPtr = rp(g_battleEntitiesModel + OFF::BEM_Player);
    }

    // résolution caméra (sera 0 si hors partie — recalculée dans le loop)
    g_cameraPtr = GetMainCamera();

    int sw=GetSystemMetrics(SM_CXSCREEN);
    int sh=GetSystemMetrics(SM_CYSCREEN);
    g_hwnd=MakeOverlay(sw,sh);
    if(!MakeDX(g_hwnd,sw,sh)) return 1;

    MSG msg{};
    while(true){
        while(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)){
            if(msg.message==WM_QUIT) goto done;
            TranslateMessage(&msg); DispatchMessageW(&msg);
        }
        DWORD ex;
        if(!GetExitCodeProcess(g_proc,&ex)||ex!=STILL_ACTIVE) break;

        // re-résoudre BEM si perdu (nouvelle partie)
        if(!g_battleEntitiesModel && g_klassAddr_BEM){
            g_battleEntitiesModel = FindInstanceByKlass(g_klassAddr_BEM);
            if(g_battleEntitiesModel)
                g_localPlayerPtr = rp(g_battleEntitiesModel + OFF::BEM_Player);
        }

        // re-résoudre caméra si perdue
        if(!g_cameraPtr)
            g_cameraPtr = GetMainCamera();

        Matrix4x4 vm{};
        if(g_cameraPtr)
            vm = ReadViewMatrix(g_cameraPtr);

        auto ents=CollectEntities();
        Draw(sw,sh,ents,vm);
        g_swap->Present(0,0);

        Sleep(16);
    }
done:
    if(g_proc) CloseHandle(g_proc);
    return 0;
}