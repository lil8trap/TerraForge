#include "terrain.hpp"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <thread>
#include <limits>
#include <utility>
namespace terra {
namespace {
int index(int x,int y,int z) {return ((x+1)*H+y)*(N+2)+(z+1);}
float rand2(int x,int z,std::uint32_t seed) {
    std::uint32_t a=std::uint32_t(x)*0x9e3779b9u ^ std::uint32_t(z)*0x85ebca6bu ^ seed;
    a^=a>>16; a*=0x7feb352du; a^=a>>15; a*=0x846ca68bu; a^=a>>16;
    return float(a & 0xffffffu)/float(0xffffffu);
}
float noise(float x,float z,std::uint32_t seed) {
    int ix=int(std::floor(x)),iz=int(std::floor(z));
    float u=x-ix,v=z-iz; u=u*u*(3-2*u); v=v*v*(3-2*v);
    auto lerp=[](float a,float b,float t){return a+(b-a)*t;};
    return lerp(lerp(rand2(ix,iz,seed),rand2(ix+1,iz,seed),u),lerp(rand2(ix,iz+1,seed),rand2(ix+1,iz+1,seed),u),v);
}
void emit(Mesh& m, const Chunk& c,int axis,int side,int slice,int i,int j,int w,int h,int mat) {
    int u=(axis+1)%3,v=(axis+2)%3;
    int p[3]={0,0,0}; p[axis]=slice+(side>0); p[u]=i; p[v]=j;
    int corners[4][3]; for(int a=0;a<4;++a) for(int b=0;b<3;++b) corners[a][b]=p[b];
    corners[1][u]+=w; corners[2][u]+=w; corners[2][v]+=h; corners[3][v]+=h;
    const int pos[6]={0,1,2,0,2,3},neg[6]={0,2,1,0,3,2};
    const float colors[MaterialCount][3]={{0,0,0},{.32f,.64f,.24f},{.45f,.29f,.16f},{.50f,.52f,.55f},{.79f,.70f,.46f},{.12f,.40f,.63f},{.41f,.25f,.12f},{.20f,.46f,.16f},{.88f,.92f,.96f}};
    const auto& col=colors[mat];
    for(int k=0;k<6;++k) {
        const int* q=corners[(side>0?pos:neg)[k]];
        float n[3]={0,0,0}; n[axis]=float(side);
        m.vertices.push_back({float(q[0]+c.key.x*N),float(q[1]),float(q[2]+c.key.z*N),n[0],n[1],n[2],col[0],col[1],col[2],float(mat)});
    }
    ++m.quads;
}
}
std::uint8_t Chunk::get(int x,int y,int z) const {
    if(x< -1 || x>N || z< -1 || z>N || y<0 || y>=H) return 0;
    return blocks[index(x,y,z)];
}
void Chunk::set(int x,int y,int z,std::uint8_t m) {
    if(x>=-1 && x<=N && z>=-1 && z<=N && y>=0 && y<H && m<MaterialCount) blocks[index(x,y,z)]=m;
}
int floorDiv(int a,int b){int q=a/b,r=a%b;return q-(r<0);}
Key chunkKey(int x,int z){return {floorDiv(x,N),floorDiv(z,N)};}
Biome biomeAt(int x,int z,std::uint32_t seed){
    float heat=noise(x*.008f,z*.008f,seed+17), relief=noise(x*.012f,z*.012f,seed+31);
    if(relief>.64f)return Biome::Mountains;
    if(heat>.62f)return Biome::Desert;
    if(heat<.43f)return Biome::Forest;
    return Biome::Plains;
}
int terrainHeight(int x,int z,std::uint32_t seed,bool classic) {
    float n=.65f*noise(x*.028f,z*.028f,seed)+.25f*noise(x*.075f,z*.075f,seed+1)+.10f*noise(x*.19f,z*.19f,seed+2);
    if(classic)return std::clamp(5+int(n*32),1,46);
    float relief=noise(x*.012f,z*.012f,seed+31);
    float mountain=std::clamp((relief-.47f)*3.8f,0.f,1.f); mountain=mountain*mountain;
    return std::clamp(11+int(n*29+mountain*34),3,H-9);
}
namespace {
// Continuous cave field: interpolated 2D slices along the vertical axis.
float caveNoise(int x,int y,int z,std::uint32_t seed){
    float t=y*.115f;int k=int(std::floor(t));t-=k;t=t*t*(3-2*t);
    float a=noise(x*.105f,z*.105f,seed+std::uint32_t(k)*1013u),b=noise(x*.105f,z*.105f,seed+std::uint32_t(k+1)*1013u);
    return a+(b-a)*t;
}
}
Chunk generate(Key key,std::uint32_t seed,bool classic) {
    Chunk c{}; c.key=key;int ox=key.x*N,oz=key.z*N;
    for(int x=-1;x<=N;++x) for(int z=-1;z<=N;++z) {
        int wx=ox+x,wz=oz+z,h=terrainHeight(wx,wz,seed,classic);
        auto biome=biomeAt(wx,wz,seed);
        bool sandy=!classic&&(biome==Biome::Desert||h<=SEA+1);
        for(int y=0;y<=h;++y){
            auto mat=y==h?(sandy?Sand:(!classic&&h>=52?Snow:Grass)):(y>=h-3?(sandy?Sand:Dirt):Stone);
            if(!classic&&y>1&&y<h-3&&y>SEA-14&&caveNoise(wx,y,wz,seed+101)>.72f)continue;
            c.set(x,y,z,mat);
        }
        if(!classic)for(int y=h+1;y<=SEA;++y)c.set(x,y,z,Water);
    }
    if(classic)return c;
    // Grid-seeded trees. Include roots outside the padded chunk so canopies match at seams.
    for(int gx=floorDiv(ox-4,7);gx<=floorDiv(ox+N+3,7);++gx)for(int gz=floorDiv(oz-4,7);gz<=floorDiv(oz+N+3,7);++gz){
        int tx=gx*7+int(rand2(gx,gz,seed+53)*6),tz=gz*7+int(rand2(gx,gz,seed+54)*6);
        auto biome=biomeAt(tx,tz,seed);float chance=rand2(gx,gz,seed+55);
        if(biome==Biome::Desert||biome==Biome::Mountains||chance>(biome==Biome::Forest?.78f:.17f))continue;
        int base=terrainHeight(tx,tz,seed);if(base<=SEA+1||base>=52)continue;
        int top=base+4+int(rand2(gx,gz,seed+56)*2);
        for(int dx=-2;dx<=2;++dx)for(int dz=-2;dz<=2;++dz)for(int y=top-1;y<=top+2;++y){
            int x=tx+dx-ox,z=tz+dz-oz;int r=y==top+2?1:2;
            if(std::abs(dx)>r||std::abs(dz)>r||std::abs(dx)+std::abs(dz)>r+1)continue;
            if(c.get(x,y,z)==Air)c.set(x,y,z,Leaves);
        }
        for(int y=base+1;y<=top;++y){int x=tx-ox,z=tz-oz;if(c.get(x,y,z)==Air||c.get(x,y,z)==Leaves)c.set(x,y,z,Wood);}
    }
    return c;
}
void applyEdits(Chunk& c,const Edits& edits){for(auto& e:edits){int x=e.first.x-c.key.x*N,z=e.first.z-c.key.z*N;c.set(x,e.first.y,z,e.second);}}
std::vector<Key> affectedChunks(Cell cell){std::vector<Key> keys;auto k=chunkKey(cell.x,cell.z);for(int dx=-1;dx<=1;++dx)for(int dz=-1;dz<=1;++dz){Key p{k.x+dx,k.z+dz};int x=cell.x-p.x*N,z=cell.z-p.z*N;if(x>=-1&&x<=N&&z>=-1&&z<=N)keys.push_back(p);}return keys;}
Mesh mesh(const Chunk& c,bool greedy) {
    Mesh result; const int d[3]={N,H,N};
    for(int axis=0;axis<3;++axis) for(int side:{-1,1}) {
        int u=(axis+1)%3,v=(axis+2)%3; int W=d[u],V=d[v];
        std::vector<int> mask(W*V);
        for(int slice=0;slice<d[axis];++slice) {
            for(int j=0;j<V;++j) for(int i=0;i<W;++i) {
                int p[3]={0,0,0}; p[axis]=slice; p[u]=i; p[v]=j;
                int a=c.get(p[0],p[1],p[2]); p[axis]+=side;
                int b=c.get(p[0],p[1],p[2]);
                mask[j*W+i]=(a!=Air && (b==Air || (a!=Water && b==Water)))?a:0;
                if(mask[j*W+i]) ++result.exposedFaces;
            }
            for(int j=0;j<V;++j) for(int i=0;i<W;++i) {
                int mat=mask[j*W+i]; if(!mat) continue;
                int w=1,h=1;
                if(greedy) {
                    while(i+w<W && mask[j*W+i+w]==mat) ++w;
                    for(;j+h<V;++h) {
                        bool ok=true; for(int k=0;k<w;++k) if(mask[(j+h)*W+i+k]!=mat){ok=false;break;}
                        if(!ok) break;
                    }
                }
                emit(result,c,axis,side,slice,i,j,w,h,mat);
                for(int y=0;y<h;++y) for(int x=0;x<w;++x) mask[(j+y)*W+i+x]=0;
            }
        }
    }
    return result;
}
std::vector<BuiltChunk> buildWorldBatch(const std::vector<Key>& keys,bool greedy,unsigned workers,std::uint32_t seed,const Edits& edits,bool classic) {
    std::vector<BuiltChunk> result(keys.size());
    if(keys.empty()) return result;
    workers=std::max(1u,std::min(workers,unsigned(keys.size())));
    std::atomic<std::size_t> next{0};
    auto work=[&] { for(;;) {auto i=next.fetch_add(1);if(i>=keys.size()) break;auto c=generate(keys[i],seed,classic);applyEdits(c,edits);auto m=mesh(c,greedy);result[i]={std::move(c),std::move(m)};} };
    std::vector<std::thread> pool; for(unsigned i=1;i<workers;++i) pool.emplace_back(work);
    work(); for(auto& t:pool) t.join(); return result;
}
std::vector<Mesh> buildBatch(const std::vector<Key>& keys,bool greedy,unsigned workers,std::uint32_t seed,bool classic){auto built=buildWorldBatch(keys,greedy,workers,seed,{},classic);std::vector<Mesh> out;out.reserve(built.size());for(auto& b:built)out.push_back(std::move(b.geometry));return out;}
std::optional<RayHit> raycast(std::array<double,3> o,std::array<double,3> d,double reach,const std::function<std::uint8_t(Cell)>& sample){
    double len=std::sqrt(d[0]*d[0]+d[1]*d[1]+d[2]*d[2]);if(!std::isfinite(len)||len<1e-12||!std::isfinite(reach)||reach<0)return {};
    int p[3],step[3];double next[3],delta[3];
    for(int i=0;i<3;++i){if(!std::isfinite(o[i])||std::abs(o[i])+reach>1e8)return {};d[i]/=len;p[i]=int(std::floor(o[i]));step[i]=d[i]>0?1:d[i]<0?-1:0;delta[i]=step[i]?std::abs(1/d[i]):std::numeric_limits<double>::infinity();next[i]=step[i]>0?(p[i]+1-o[i])/d[i]:step[i]<0?(p[i]-o[i])/d[i]:delta[i];}
    Cell prev{p[0],p[1],p[2]};bool hasPrev=false;double t=0;
    while(t<=reach){Cell c{p[0],p[1],p[2]};auto m=sample(c);if(m!=Air&&m!=Water)return RayHit{c,prev,t,hasPrev};prev=c;hasPrev=true;int axis=0;if(next[1]<next[axis])axis=1;if(next[2]<next[axis])axis=2;t=next[axis];p[axis]+=step[axis];next[axis]+=delta[axis];}
    return {};
}
}
