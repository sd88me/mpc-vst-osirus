extern "C" {
#include "engine.h"
}
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <thread>
#include <cstring>
#include <string>
static long vm(const char*k){char l[256];FILE*f=fopen("/proc/self/status","r");long r=0;while(fgets(l,256,f)){if(!strncmp(l,k,strlen(k))){sscanf(l+strlen(k)+1,"%ld",&r);break;}}fclose(f);return r;}
static long rss_mb(){ long a,r; FILE*f=fopen("/proc/self/statm","r"); fscanf(f,"%ld %ld",&a,&r); fclose(f); return r*4/1024; }
static std::string get(const mpc_engine_t*e,void*i,const char*k){char b[8192]={0}; if(e->get_param(i,k,b,sizeof b)<=0) return ""; return b;}
int main(int c,char**v){
  const mpc_engine_t*e=mpc_engine(); void*i=e->create(v[1]);
  auto wait=[&]{ std::this_thread::sleep_for(std::chrono::milliseconds(300)); for(int w=0;get(e,i,"is_loading")=="1"&&w<600;w++) std::this_thread::sleep_for(std::chrono::milliseconds(100)); };
  wait(); printf("boot: %s rss=%ldMB\n",get(e,i,"rom_name").c_str(),rss_mb());
  int16_t buf[256]; int n=c>2?atoi(v[2]):10;
  for(int k=1;k<=n;k++){
    e->set_param(i,"rom_index",std::to_string(k%3).c_str());
    std::this_thread::sleep_for(std::chrono::milliseconds(1500));
    for(int w=0;w<400&&get(e,i,"rom_name").find("switching")!=std::string::npos;w++){ e->render(i,buf,128); std::this_thread::sleep_for(std::chrono::milliseconds(100)); }
    for(int b=0;b<200;b++){e->render(i,buf,128);}
    printf("switch %d -> %s rss=%ldMB vsz=%ldMB thr=%ld\n",k,get(e,i,"rom_name").c_str(),rss_mb(),vm("VmSize")/1024,vm("Threads")); fflush(stdout);
  }
}
