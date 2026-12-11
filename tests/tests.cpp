#include "terrain.hpp"
#include <cmath>
#include <iostream>
#include <cstdlib>
using namespace terra;
void check(bool ok,const char* msg){if(!ok){std::cerr<<"FAIL: "<<msg<<'\n';std::exit(1);}}
double area(const Mesh& m){double total=0;for(size_t i=0;i<m.vertices.size();i+=3){auto a=m.vertices[i],b=m.vertices[i+1],c=m.vertices[i+2];double x=(b.y-a.y)*(c.z-a.z)-(b.z-a.z)*(c.y-a.y),y=(b.z-a.z)*(c.x-a.x)-(b.x-a.x)*(c.z-a.z),z=(b.x-a.x)*(c.y-a.y)-(b.y-a.y)*(c.x-a.x);check(x*a.nx+y*a.ny+z*a.nz>0,"outward winding");total+=std::sqrt(x*x+y*y+z*z)/2;}return total;}
int main(){
    Chunk c{};check(mesh(c).quads==0,"empty chunk");c.set(2,2,2,1);check(mesh(c).quads==6,"single cube");c.set(3,2,2,1);check(mesh(c,false).quads==10,"adjacent cubes face-only");check(mesh(c,true).quads==6,"adjacent cubes greedy");check(area(mesh(c))==10,"surface area preserved");
    Chunk seam{};seam.set(N-1,2,2,1);seam.set(N,2,2,1);check(mesh(seam).quads==5,"neighbor face hidden");
    auto a=generate({-1,0}),b=generate({0,0});for(int y=0;y<H;++y)for(int z=0;z<N;++z){check(a.get(N,y,z)==b.get(0,y,z),"positive seam");check(a.get(N-1,y,z)==b.get(-1,y,z),"negative seam");}
    check(a.blocks==generate({-1,0}).blocks,"deterministic generation");
    auto plain=mesh(a,false),greedy=mesh(a,true);check(plain.quads>=greedy.quads,"mesh reduction");check(area(plain)==area(greedy),"same total terrain area");check(area(greedy)==greedy.exposedFaces,"face count equals area");
    std::vector<Key> keys={{0,0},{-1,0},{0,-1},{1,1}};auto serial=buildBatch(keys,true,1),parallel=buildBatch(keys,true,4);for(size_t i=0;i<keys.size();++i){check(serial[i].quads==parallel[i].quads,"parallel counts");check(serial[i].vertices.size()==parallel[i].vertices.size(),"parallel vertices");for(size_t j=0;j<serial[i].vertices.size();++j){auto p=serial[i].vertices[j],q=parallel[i].vertices[j];check(p.x==q.x&&p.y==q.y&&p.z==q.z&&p.nx==q.nx&&p.ny==q.ny&&p.nz==q.nz&&p.r==q.r&&p.g==q.g&&p.b==q.b&&p.material==q.material,"parallel vertex equality");}}
    // V2: deterministic seams across several biomes and negative world coordinates.
    std::array<int,MaterialCount> counts{};std::array<int,4> biomes{};int caves=0;
    for(int x=-5;x<=5;++x)for(int z=-5;z<=5;++z){auto c=generate({x,z}),right=generate({x+1,z}),forward=generate({x,z+1});for(int y=0;y<H;++y)for(int i=0;i<N;++i){check(c.get(N,y,i)==right.get(0,y,i),"V2 east seam");check(c.get(N-1,y,i)==right.get(-1,y,i),"V2 east padded seam");check(c.get(i,y,N)==forward.get(i,y,0),"V2 south seam");check(c.get(i,y,N-1)==forward.get(i,y,-1),"V2 south padded seam");}
        for(int i=0;i<N;++i)for(int j=0;j<N;++j){int wx=x*N+i,wz=z*N+j;biomes[int(biomeAt(wx,wz))]++;for(int y=0;y<H;++y){auto m=c.get(i,y,j);counts[m]++;if(m==Air&&y>1&&y<terrainHeight(wx,wz)-3)caves++;}}}
    check(counts[Water]>0,"water generated");check(counts[Wood]>0&&counts[Leaves]>0,"trees generated");check(counts[Sand]>0,"sand generated");check(caves>0,"caves generated");for(int x=-1024;x<=1024;x+=8)for(int z=-1024;z<=1024;z+=8)++biomes[int(biomeAt(x,z))];for(auto n:biomes)check(n>0,"all four biomes present across world");
    check(floorDiv(-1,N)==-1&&floorDiv(-16,N)==-1&&floorDiv(-17,N)==-2,"negative chunk division");
    Cell border{-1,20,0};Edits edits{{border,Wood}};auto left=generate({-1,0}),east=generate({0,0}),south=generate({-1,-1});applyEdits(left,edits);applyEdits(east,edits);applyEdits(south,edits);check(left.get(N-1,20,0)==Wood&&east.get(-1,20,0)==Wood&&south.get(N-1,20,N)==Wood,"edit updates padded borders");check(affectedChunks(border).size()==4,"corner invalidation");
    edits[border]=Air;applyEdits(left,edits);check(left.get(N-1,20,0)==Air,"destruction stored");auto reb=buildWorldBatch({{-1,0}},true,2,42,edits);check(reb[0].chunk.get(N-1,20,0)==Air,"edit survives reload");
    Chunk wet{};wet.set(2,2,2,Water);wet.set(3,2,2,Stone);check(mesh(wet,false).quads==11,"water-solid interface emitted only from solid");wet.set(3,2,2,Water);check(mesh(wet,false).quads==10,"internal water faces hidden");
    auto sampler=[](Cell c)->std::uint8_t{if(c==Cell{-3,5,0})return Stone;if(c==Cell{-2,5,0})return Water;return Air;};
    auto hit=raycast({.5,5.5,.5},{-2,0,0},10,sampler);check(hit&&hit->block==Cell{-3,5,0}&&hit->previous==Cell{-2,5,0}&&std::abs(hit->distance-2.5)<1e-8,"negative ray with water pass-through");
    check(!raycast({.5,5.5,.5},{-1,0,0},2,sampler),"ray reach");check(!raycast({.5,5.5,.5},{0,0,0},10,sampler),"zero ray");auto inside=raycast({-2.5,5.5,.5},{1,0,0},2,sampler);check(inside&&!inside->hasPrevious,"ray starts inside block");
    std::cout<<"All original and V2 terrain tests passed.\n";
}
