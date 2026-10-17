#pragma once
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>

namespace circle {
// Fixed ASCII console, separate from Circle Wire. Oversized lines are discarded whole.
class Console {
public:
  struct Request { uint32_t id=0,session=0,hash=0; const char* command=nullptr; };
  bool feed(char ch) {
    if(ch=='\r') return false;
    if(ch=='\n') {
      buffer_[size_]=0; size_=0;
      if(overflow_) { overflow_=false; buffer_[0]=0; return false; }
      return buffer_[0]!=0;
    }
    if(uint8_t(ch)<32 || uint8_t(ch)>126) { overflow_=true; return false; }
    if(size_<sizeof(buffer_)-1) buffer_[size_++]=ch; else overflow_=true;
    return false;
  }
  bool request(Request& out) const {
    const char* p=buffer_; out={};
    if(*p=='@') {
      ++p; if(*p<'1'||*p>'9') return false;
      char* end=nullptr; errno=0; unsigned long id=strtoul(p,&end,10);
      if(errno || !id || id>0xffffffffUL || *end!=':') return false;
      p=end+1; if(*p<'1'||*p>'9') return false;
      errno=0; unsigned long session=strtoul(p,&end,10);
      if(errno || !session || session>0xffffffffUL || *end!=' ') return false;
      out.id=uint32_t(id); out.session=uint32_t(session); p=end+1;
    }
    if(!*p) return false;
    out.command=p; out.hash=2166136261UL;
    while(*p) { out.hash^=uint8_t(*p++); out.hash*=16777619UL; }
    return true;
  }
  // 0=new request, 1=repeat success, -1=repeat rejection, -2=ID reused for other data.
  int prior(const Request& request) const {
    if(!request.id) return 0;
    for(const auto& item:history_) if(item.id==request.id)
      return item.hash!=request.hash?-2:item.ok?1:-1;
    return 0;
  }
  void remember(const Request& request,bool ok) {
    if(request.id) { history_[cursor_]={request.id,request.hash,ok}; cursor_=(cursor_+1)%8; }
  }
private:
  struct Applied {
    uint32_t id,hash; bool ok;
    Applied(uint32_t i=0,uint32_t h=0,bool o=false):id(i),hash(h),ok(o) {}
  };
  char buffer_[128]{}; uint8_t size_=0,cursor_=0; bool overflow_=false;
  Applied history_[8]{};
};
} // namespace circle
