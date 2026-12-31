#include <windows.h>
#include <cwchar>
static bool oldKey=true,newKey=false;
static LSTATUS WINAPI openFixture(HKEY,LPCWSTR name,DWORD,REGSAM,PHKEY result){
 const bool found=(!wcscmp(name,L"Waymark")&&oldKey)||(!wcscmp(name,L"Fixmere")&&newKey);
 if(found)*result=reinterpret_cast<HKEY>(1);
 return found?ERROR_SUCCESS:ERROR_FILE_NOT_FOUND;
}
static LSTATUS WINAPI closeFixture(HKEY){return ERROR_SUCCESS;}
#define RegOpenKeyExW openFixture
#define RegCloseKey closeFixture
#include "../src/brand_migration.hpp"
#undef RegOpenKeyExW
#undef RegCloseKey
#include <filesystem>
#include <fstream>
namespace fs=std::filesystem;
static BOOL WINAPI refuseMove(LPCWSTR,LPCWSTR,DWORD){SetLastError(ERROR_SHARING_VIOLATION);return FALSE;}
static LSTATUS WINAPI refuseRename(HKEY,LPCWSTR,LPCWSTR){return ERROR_ACCESS_DENIED;}
static LSTATUS WINAPI renameFixture(HKEY,LPCWSTR oldName,LPCWSTR newName){
 if(!oldKey||newKey||wcscmp(oldName,L"Waymark")||wcscmp(newName,L"Fixmere"))return ERROR_INVALID_PARAMETER;
 oldKey=false;newKey=true;
 return ERROR_SUCCESS;
}
int main(){
 const auto unique=L"FixmereMigrationFixture-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(GetTickCount64());
 const auto scratch=fs::temp_directory_path()/unique;
 fs::create_directories(scratch/L"Waymark");
 std::ofstream(scratch/L"Waymark"/L"settings.ini")<<"preserved";
 const bool fallback=brand_migration::folder(scratch.wstring(),L"Fixmere",L"Waymark",refuseMove)==scratch/L"Waymark"&&
  fs::exists(scratch/L"Waymark"/L"settings.ini")&&!fs::exists(scratch/L"Fixmere");
 std::ofstream(scratch/L"Fixmere")<<"unrelated";
 const bool blockedName=brand_migration::localHome(scratch.wstring())==scratch/L"Waymark"&&
  fs::file_size(scratch/L"Waymark"/L"settings.ini")==9&&fs::file_size(scratch/L"Fixmere")==9;
 fs::remove(scratch/L"Fixmere");
 const auto migrated=brand_migration::localHome(scratch.wstring());
 const bool moved=fs::path(migrated)==scratch/L"Fixmere"&&!fs::exists(scratch/L"Waymark")&&
  fs::file_size(scratch/L"Fixmere"/L"settings.ini")==9;
 fs::create_directory(scratch/L"Waymark");
 const bool kept=brand_migration::localHome(scratch.wstring())==migrated&&fs::is_directory(scratch/L"Waymark");
 fs::remove_all(scratch);
 const bool registryFallback=brand_migration::registry(nullptr,L"Fixmere",L"Waymark",refuseRename)==L"Waymark"&&oldKey&&!newKey;
 const bool registryMoved=brand_migration::registry(nullptr,L"Fixmere",L"Waymark",renameFixture)==L"Fixmere"&&!oldKey&&newKey;
 oldKey=true;
 const bool registryKept=brand_migration::registry(nullptr,L"Fixmere",L"Waymark",renameFixture)==L"Fixmere"&&oldKey&&newKey;
 return moved&&kept&&fallback&&blockedName&&registryFallback&&registryMoved&&registryKept?0:1;
}
