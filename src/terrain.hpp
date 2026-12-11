#pragma once
#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <vector>
namespace terra {
constexpr int N=16, H=80, SEA=24;
enum Material : std::uint8_t { Air, Grass, Dirt, Stone, Sand, Water, Wood, Leaves, Snow, MaterialCount };
enum class Biome { Plains, Forest, Desert, Mountains };
struct Key { int x,z; bool operator==(const Key& b) const {return x==b.x && z==b.z;} bool operator<(const Key& b) const {return x<b.x || (x==b.x && z<b.z);} };
struct Cell {int x,y,z; bool operator==(const Cell& b) const {return x==b.x&&y==b.y&&z==b.z;} bool operator<(const Cell& b) const {return x!=b.x?x<b.x:y!=b.y?y<b.y:z<b.z;} };
using Edits=std::map<Cell,std::uint8_t>;
struct Vertex { float x,y,z,nx,ny,nz,r,g,b,material; };
struct Mesh { std::vector<Vertex> vertices; std::uint64_t quads=0, exposedFaces=0; };
struct Chunk {
    Key key{};
    std::array<std::uint8_t,(N+2)*H*(N+2)> blocks{};
    std::uint8_t get(int x,int y,int z) const;
    void set(int x,int y,int z,std::uint8_t material);
};
struct BuiltChunk {Chunk chunk; Mesh geometry;};
int floorDiv(int value,int divisor);
Key chunkKey(int x,int z);
Biome biomeAt(int x,int z,std::uint32_t seed=42);
int terrainHeight(int x,int z,std::uint32_t seed=42,bool classic=false);
Chunk generate(Key key,std::uint32_t seed=42,bool classic=false);
void applyEdits(Chunk& chunk,const Edits& edits);
std::vector<Key> affectedChunks(Cell cell);
Mesh mesh(const Chunk& chunk,bool greedy=true);
std::vector<BuiltChunk> buildWorldBatch(const std::vector<Key>& keys,bool greedy,unsigned workers,std::uint32_t seed=42,const Edits& edits={},bool classic=false);
std::vector<Mesh> buildBatch(const std::vector<Key>& keys,bool greedy,unsigned workers,std::uint32_t seed=42,bool classic=false);
struct RayHit {Cell block, previous; double distance; bool hasPrevious;};
std::optional<RayHit> raycast(std::array<double,3> origin,std::array<double,3> direction,double reach,const std::function<std::uint8_t(Cell)>& sample);
}
