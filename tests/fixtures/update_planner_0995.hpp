#pragma once
// The 0.9.9.5 planner exercises the previous repository contract against the bridge assets.
namespace update_planner_0995 {
using updater::Mode;
using home_updates::Asset;
using home_updates::Result;
using home_updates::versionParts;
#define WAYMARK_VERSION_ASCII "0.9.9.5"
#define WAYMARK_RELEASE_URL "https://github.com/mcekinci/Waymark/releases/"
inline bool safeUrl(std::string_view url) {
 constexpr std::string_view prefix=WAYMARK_RELEASE_URL;
 if(url.size()<=prefix.size()||url.size()>512||url.substr(0,prefix.size())!=prefix)return false;
 url.remove_prefix(prefix.size());
 // A release tag with a numeric version needs no escaping or path normalization.
 if(url.substr(0,4)!="tag/")return false;
 url.remove_prefix(4);
 return url.size()<=48&&versionParts(url).has_value();
}
inline std::string package(Mode mode,const std::string& version){
 switch(mode){
 case Mode::Files:return "Waymark-File-Manager-"+version+".zip";
 case Mode::Setup:return "Waymark-Setup-"+version+".exe";
 case Mode::Packed:return "Waymark-Suite-"+version+".zip";
 case Mode::Plain:return "Waymark-Portable-Plain-"+version+".zip";
 default:return {};
 }
}
struct Plan {
 Asset sums,signature,payload;
 bool ready()const{return payload.size!=0;}
};
inline Plan plan(const Result& r,Mode mode){
 if(mode==Mode::Page||r.state!=home_updates::State::Newer||!safeUrl(r.url)||
    home_updates::compare(r.version,WAYMARK_VERSION_ASCII)!=1||r.version.front()=='v')return {};
 auto tag=r.url.substr(r.url.rfind('/')+1);
 if(tag!=r.version&&tag!="v"+r.version)return {};
 auto find=[&](const std::string& name,size_t limit){
  Asset result;
  for(const auto& item:r.assets)if(item.name==name){
   if(result.size||!item.size||item.size>limit||item.url!=WAYMARK_RELEASE_URL "download/"+tag+"/"+name)return Asset{};
   result=item;
  }
  return result;
 };
 Plan p{find("SHA256SUMS.txt",65536),find("SHA256SUMS.txt.sig",64),find(update_planner_0995::package(mode,r.version),128*1024*1024)};
 return p.sums.size&&p.signature.size==64?p:Plan{};
}
#undef WAYMARK_RELEASE_URL
#undef WAYMARK_VERSION_ASCII
}
