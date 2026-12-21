#include "windows/ratios.h"
#include "layout/bindings.h"

namespace ferry::layout {
std::wstring displayKey(const std::wstring& device) {
    // The GDI display number can change when a monitor is reconnected.
    for(int retry=0;retry<3;++retry) {
        UINT32 n{},m{};
        if(GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS,&n,&m)!=ERROR_SUCCESS) break;
        std::vector<DISPLAYCONFIG_PATH_INFO> paths(n);
        std::vector<DISPLAYCONFIG_MODE_INFO> modes(m);
        LONG result=QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS,&n,paths.data(),&m,modes.data(),nullptr);
        if(result==ERROR_INSUFFICIENT_BUFFER) continue;
        if(result!=ERROR_SUCCESS) break;
        std::wstring key;
        for(UINT32 i=0;i<n;++i) {
            auto& p=paths[i];
            DISPLAYCONFIG_SOURCE_DEVICE_NAME source{};
            source.header={DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME,sizeof(source),p.sourceInfo.adapterId,p.sourceInfo.id};
            if(DisplayConfigGetDeviceInfo(&source.header)!=ERROR_SUCCESS || device!=source.viewGdiDeviceName) continue;
            DISPLAYCONFIG_TARGET_DEVICE_NAME target{};
            target.header={DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME,sizeof(target),p.targetInfo.adapterId,p.targetInfo.id};
            if(!key.empty() || DisplayConfigGetDeviceInfo(&target.header)!=ERROR_SUCCESS || !*target.monitorDevicePath)
                return {};
            key=target.monitorDevicePath;
        }
        return key;
    }
    return {};
}
namespace {
struct Record {DWORD x,y,second,mirror;};
constexpr DWORD scale=1000000;
std::wstring valueName(const std::wstring& key,Pattern p) {
    return L"RatiosV1."+std::to_wstring(int(p))+L"."+key;
}
bool validRecord(const Record& r,Pattern p) {
    return r.x && r.x<scale && r.y && r.y<scale && r.second && r.second<scale &&
        (p!=Pattern::thirds || r.x<r.second) &&
        (!r.mirror || (r.mirror==1 && (p==Pattern::wide || p==Pattern::mainSide)));
}
}
Spec loadSpec(HKEY root,const std::wstring& key,Pattern p) {
    Record r{};DWORD n=sizeof(r);
    if(key.empty() || RegGetValueW(root,settingsKey,valueName(key,p).c_str(),RRF_RT_REG_BINARY,nullptr,&r,&n)!=ERROR_SUCCESS ||
        n!=sizeof(r) || !validRecord(r,p)) return preset(p);
    return {p,double(r.x)/scale,double(r.y)/scale,double(r.second)/scale,r.mirror!=0};
}
bool saveSpec(HKEY root,const std::wstring& key,const Spec& s) {
    auto pack=[](double x){return DWORD(std::lround(x*scale));};
    Record r{pack(s.x),pack(s.y),pack(s.second),s.mirror?1u:0u};
    return !key.empty() && validRecord(r,s.pattern) &&
        RegSetKeyValueW(root,settingsKey,valueName(key,s.pattern).c_str(),REG_BINARY,&r,sizeof(r))==ERROR_SUCCESS;
}
}
