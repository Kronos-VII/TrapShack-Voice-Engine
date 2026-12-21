// Offline renderer used by the before/after measurements. It only touches the
// public Engine API, so the same file builds against v0.4.1 and later.
//   tve_render <jobs.txt> [key=value ...]
// Each job line: input.f32|output.f32|floor|voice|quiet|loud
#include "VoiceDSP.h"
#include <atomic>
#include <chrono>
#include <fstream>
#include <iostream>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <thread>
#include <vector>
#if defined(_M_X64) || defined(__x86_64__)
#include <immintrin.h>
#endif

int main(int argc,char** argv){
    if(argc<2)return 2;
    std::map<std::string,float> o{{"rate",48000},{"block",128},{"channels",1},{"threads",6}};
    for(int i=2;i<argc;++i){std::string a=argv[i];const auto e=a.find('=');o[a.substr(0,e)]=std::stof(a.substr(e+1));}
    auto get=[&](const char* k,float d){const auto it=o.find(k);return it==o.end()?d:it->second;};
    tve::Settings s;
    s.enabled=get("bypass",0)<.5f;s.denoise=get("denoise",1)>.5f;s.gate=get("gate",1)>.5f;s.tone=get("tone",1)>.5f;
    s.compressor=get("compressor",1)>.5f;s.gain=get("gain",1)>.5f;s.deesser=get("deesser",1)>.5f;
    s.noiseAmount=get("noiseAmount",.72f);s.gateAmount=get("gateAmount",.75f);s.gateThresholdTrimDb=get("trim",0);
    std::vector<std::string> jobs;{std::ifstream f(argv[1]);std::string l;while(std::getline(f,l))if(!l.empty())jobs.push_back(l);}
    const double rate=o["rate"];const int block=static_cast<int>(o["block"]),nc=static_cast<int>(o["channels"]);
    std::atomic<std::size_t> next{0};std::atomic<int> latency{0};
    auto work=[&]{
#if defined(_M_X64) || defined(__x86_64__)
        _mm_setcsr(_mm_getcsr()|0x8040); // The plugin processes under ScopedNoDenormals.
#endif
        for(std::size_t j;(j=next++)<jobs.size();){
            std::stringstream ss(jobs[j]);std::vector<std::string> f;for(std::string t;std::getline(ss,t,'|');)f.push_back(t);
            std::ifstream in(f[0],std::ios::binary|std::ios::ate);const auto bytes=static_cast<std::size_t>(in.tellg());in.seekg(0);
            std::vector<float> x(bytes/4);in.read(reinterpret_cast<char*>(x.data()),static_cast<std::streamsize>(bytes));
            auto e=std::make_unique<tve::Engine>();e->prepare(rate,nc);latency=e->latency();
            if(f.size()>=6)e->restore({std::stof(f[2]),std::stof(f[3]),std::stof(f[4]),std::stof(f[5]),{},false});
#if TVE_LEARNED_VOICE
            if(o.count("voice"))e->restoreVoice({get("voice",0),get("body",-5)});
            if(o.count("setup"))e->startCalibration(); // the scene opens with the user talking
#endif
            std::vector<float> right(static_cast<std::size_t>(block));
            for(std::size_t p=0;p<x.size();p+=static_cast<std::size_t>(block)){
                const int n=static_cast<int>(std::min<std::size_t>(static_cast<std::size_t>(block),x.size()-p));
                std::copy_n(x.data()+p,n,right.data());float* c[]={x.data()+p,right.data()};
                e->process(c,nc,n,s);
            }
#if TVE_LEARNED_VOICE
            if(o.count("setup"))std::ofstream(f[1]+".setup")<<static_cast<int>(e->meter.stage.load())<<" "<<static_cast<int>(e->meter.calibrationIssue.load())<<" "<<e->calibration().voiceDb<<" "<<e->calibration().floorDb<<" "<<e->learnedVoice().levelDb;
#endif
            std::ofstream(f[1],std::ios::binary).write(reinterpret_cast<const char*>(x.data()),static_cast<std::streamsize>(bytes));
        }
    };
    std::vector<std::thread> t;for(int i=0;i<static_cast<int>(o["threads"]);++i)t.emplace_back(work);for(auto& k:t)k.join();
    std::cout<<"latency "<<latency<<"\n";
}
