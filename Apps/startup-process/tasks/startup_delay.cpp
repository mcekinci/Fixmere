#define NOMINMAX
#include <windows.h>
#include "startup_delay.hpp"
#include <taskschd.h>
#include <sddl.h>
#include <comdef.h>
#include <wrl/client.h>
#pragma comment(lib,"taskschd.lib")
#pragma comment(lib,"ole32.lib")
#pragma comment(lib,"advapi32.lib")
#pragma comment(lib,"oleaut32.lib")
#pragma comment(lib,"comsuppw.lib")
namespace startup_delay {
namespace {
using Microsoft::WRL::ComPtr;
template<class Work> HRESULT withRoot(Work work){
 const HRESULT com=CoInitializeEx(nullptr,COINIT_MULTITHREADED);if(FAILED(com)&&com!=RPC_E_CHANGED_MODE)return com;
 HRESULT hr=E_FAIL;
 try{ComPtr<ITaskService> service;ComPtr<ITaskFolder> root;const _variant_t none;
  hr=CoCreateInstance(CLSID_TaskScheduler,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&service));
  if(SUCCEEDED(hr))hr=service->Connect(none,none,none,none);
  if(SUCCEEDED(hr))hr=service->GetFolder(_bstr_t(L"\\"),&root);
  if(SUCCEEDED(hr))hr=work(root.Get());
 }catch(const _com_error& e){hr=e.Error();}
 if(SUCCEEDED(com))CoUninitialize();
 return hr;
}
bool absent(HRESULT hr){return hr==HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND)||hr==HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND);}
bool ours(const std::wstring& path){return path.size()>wcslen(folder)&&!path.compare(0,wcslen(folder),folder)&&path.find(L'\\',wcslen(folder))==path.npos;}
HRESULT xmlOf(IRegisteredTask* task,std::wstring& out){BSTR text=nullptr;const HRESULT hr=task->get_Xml(&text);if(SUCCEEDED(hr))out=text?text:L"";SysFreeString(text);return hr;}
bool sameAccount(const std::wstring& stored,const std::wstring& sid){
 if(!_wcsicmp(stored.c_str(),sid.c_str()))return true;
 BYTE found[SECURITY_MAX_SID_SIZE];DWORD size=sizeof(found),length=256;wchar_t domain[256]{};SID_NAME_USE use{};wchar_t* text=nullptr;
 if(stored.empty()||!LookupAccountNameW(nullptr,stored.c_str(),found,&size,domain,&length,&use)||!ConvertSidToStringSidW(found,&text))return false;
 const bool match=!_wcsicmp(text,sid.c_str());LocalFree(text);return match;
}
}
HRESULT set(const std::wstring& path,const std::wstring& definition,bool everyone){
 if(!ours(path))return E_INVALIDARG;
 return withRoot([&](ITaskFolder* root){
  ComPtr<IRegisteredTask> old,read;const _variant_t none;std::wstring before,stored;const auto logon=everyone?TASK_LOGON_GROUP:TASK_LOGON_INTERACTIVE_TOKEN;
  HRESULT hr=root->GetTask(_bstr_t(path.c_str()),&old);if(FAILED(hr)&&!absent(hr))return hr;
  if(old){hr=xmlOf(old.Get(),before);if(FAILED(hr))return hr;if(!made(before))return HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS);}
  const auto store=[&](const std::wstring& xml){ComPtr<IRegisteredTask> task;return root->RegisterTask(_bstr_t(path.c_str()),_bstr_t(xml.c_str()),TASK_CREATE_OR_UPDATE,none,none,logon,none,&task);};
  hr=store(definition);if(FAILED(hr))return hr;
  VARIANT_BOOL on=VARIANT_FALSE;hr=root->GetTask(_bstr_t(path.c_str()),&read);if(SUCCEEDED(hr))hr=read->get_Enabled(&on);if(SUCCEEDED(hr))hr=xmlOf(read.Get(),stored);
  if(SUCCEEDED(hr)&&(on!=VARIANT_TRUE||!same(stored,definition)||!sameAccount(account(stored),account(definition))))hr=HRESULT_FROM_WIN32(ERROR_REVISION_MISMATCH);
  if(FAILED(hr)){if(old)store(before);else root->DeleteTask(_bstr_t(path.c_str()),0);} /* not what was asked for: put back what was there */
  return hr;});
}
HRESULT remove(const std::wstring& path){
 if(!ours(path))return E_INVALIDARG;
 return withRoot([&](ITaskFolder* root){
  ComPtr<IRegisteredTask> old;HRESULT hr=root->GetTask(_bstr_t(path.c_str()),&old);if(FAILED(hr)&&!absent(hr))return hr;
  if(old){std::wstring xml;hr=xmlOf(old.Get(),xml);if(FAILED(hr))return hr;if(!made(xml))return HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS);}
  hr=root->DeleteTask(_bstr_t(path.c_str()),0);if(FAILED(hr)&&!absent(hr))return hr;
  ComPtr<IRegisteredTask> still;if(!absent(root->GetTask(_bstr_t(path.c_str()),&still)))return HRESULT_FROM_WIN32(ERROR_REVISION_MISMATCH);
  /* leave nothing behind: a folder that still holds a task refuses this */
  root->DeleteFolder(_bstr_t(L"\\Fixmere\\Delayed start"),0);root->DeleteFolder(_bstr_t(L"\\Fixmere"),0);return S_OK;});
}
}
