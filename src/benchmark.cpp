#include "terrain.hpp"
#include <algorithm>
#include <chrono>
#include <iomanip>
#include <iostream>
#include <thread>
#include <string>
int main(int argc,char** argv){
    bool classic=false;int radius=4; try {for(int i=1;i<argc;++i){if(std::string(argv[i])=="--classic")classic=true;else radius=std::stoi(argv[i]);}}catch(...){std::cerr<<"Usage: terra_bench [radius 0..12] [--classic]\n";return 1;}
    if(radius<0||radius>12){std::cerr<<"Radius must be 0..12\n";return 1;}
    std::vector<terra::Key> keys;for(int x=-radius;x<=radius;++x)for(int z=-radius;z<=radius;++z) keys.push_back({x,z});
    unsigned threads=std::max(1u,std::min(8u,std::thread::hardware_concurrency()));
    std::cout<<"mode,workers,chunks,median_ms,quads,triangles,vertex_bytes,exposed_faces\n";
    for(bool greedy:{false,true}) for(unsigned w:{1u,threads}) {
        std::vector<double> times; std::uint64_t q=0,b=0,f=0;
        for(int run=0;run<5;++run){auto start=std::chrono::steady_clock::now();auto meshes=terra::buildBatch(keys,greedy,w,42,classic);auto end=std::chrono::steady_clock::now();times.push_back(std::chrono::duration<double,std::milli>(end-start).count());q=b=f=0;for(auto& m:meshes){q+=m.quads;b+=m.vertices.size()*sizeof(terra::Vertex);f+=m.exposedFaces;}}
        std::sort(times.begin(),times.end());std::cout<<(greedy?"greedy":"face-only")<<','<<w<<','<<keys.size()<<','<<std::fixed<<std::setprecision(2)<<times[2]<<','<<q<<','<<q*2<<','<<b<<','<<f<<'\n';
    }
}
