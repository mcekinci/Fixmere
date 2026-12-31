#pragma once
template<class EqualChar> bool NameWildcard(const wchar_t* text,const wchar_t* pattern,unsigned n,EqualChar equal) {
    unsigned t=0,p=0,star=0xffffffffu,retry=0;
    while (text[t]) {
        if (p<n && pattern[p]!=L'*' && (pattern[p]==L'?' || equal(text[t],pattern[p]))) { ++t; ++p; }
        else if (p<n && pattern[p]==L'*') { star=p++; retry=t; }
        else if (star!=0xffffffffu) { p=star+1; t=++retry; }
        else return false;
    }
    while (p<n && pattern[p]==L'*') ++p;
    return p==n;
}
template<class EqualChar> bool NameContains(const wchar_t* text,const wchar_t* part,unsigned n,EqualChar equal) {
    for (;*text;++text) { unsigned i=0; while (i<n && text[i] && equal(text[i],part[i])) ++i; if (i==n) return true; }
    return false;
}
// plain: a part without * or ? also matches inside a name, as in a search box.
template<class EqualChar> bool NameMatches(const wchar_t* name,const wchar_t* list,bool empty,EqualChar equal,bool plain=false) {
    if (!*list) return empty;
    const wchar_t* start=list; bool wild=false;
    for (const wchar_t* p=list;;++p) if (!*p || *p==L';') {
        const auto n=static_cast<unsigned>(p-start);
        if (n && (NameWildcard(name,start,n,equal) || (plain && !wild && NameContains(name,start,n,equal)))) return true;
        if (!*p) break;
        start=p+1; wild=false;
    } else if (*p==L'*' || *p==L'?') wild=true;
    return false;
}
