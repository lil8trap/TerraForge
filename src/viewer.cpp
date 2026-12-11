#define GLFW_INCLUDE_NONE
#ifdef __APPLE__
#include <OpenGL/gl3.h>
#else
#define GL_GLEXT_PROTOTYPES
#include <GL/gl.h>
#include <GL/glext.h>
#endif
#include <GLFW/glfw3.h>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include "terrain.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <deque>
#include <future>
#include <iomanip>
#include <iostream>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
using namespace terra;
namespace {
constexpr int radius=4, shadowSize=2048;
const glm::vec3 sun=glm::normalize(glm::vec3(.55f,1.f,.38f));
struct GPU {GLuint vao=0,vbo=0; GLsizei count=0;};
struct Resident {Chunk chunk; GPU gpu;};
void destroy(GPU& g){glDeleteBuffers(1,&g.vbo);glDeleteVertexArrays(1,&g.vao);g={};}
GPU upload(const Mesh& m){GPU g;g.count=GLsizei(m.vertices.size());glGenVertexArrays(1,&g.vao);glGenBuffers(1,&g.vbo);glBindVertexArray(g.vao);glBindBuffer(GL_ARRAY_BUFFER,g.vbo);glBufferData(GL_ARRAY_BUFFER,m.vertices.size()*sizeof(Vertex),m.vertices.data(),GL_STATIC_DRAW);for(GLuint a=0;a<3;++a){glEnableVertexAttribArray(a);glVertexAttribPointer(a,3,GL_FLOAT,GL_FALSE,sizeof(Vertex),reinterpret_cast<void*>(std::size_t(a)*3*sizeof(float)));}glEnableVertexAttribArray(3);glVertexAttribPointer(3,1,GL_FLOAT,GL_FALSE,sizeof(Vertex),reinterpret_cast<void*>(offsetof(Vertex,material)));glBindVertexArray(0);return g;}
GLuint shader(GLenum type,const char* src){GLuint s=glCreateShader(type);glShaderSource(s,1,&src,nullptr);glCompileShader(s);GLint ok;glGetShaderiv(s,GL_COMPILE_STATUS,&ok);if(!ok){char log[4096];glGetShaderInfoLog(s,sizeof(log),nullptr,log);glDeleteShader(s);throw std::runtime_error(log);}return s;}
GLuint program(const char* vs,const char* fs){GLuint v=shader(GL_VERTEX_SHADER,vs),f=shader(GL_FRAGMENT_SHADER,fs),p=glCreateProgram();glAttachShader(p,v);glAttachShader(p,f);glLinkProgram(p);glDeleteShader(v);glDeleteShader(f);GLint ok;glGetProgramiv(p,GL_LINK_STATUS,&ok);if(!ok){char log[4096];glGetProgramInfoLog(p,sizeof(log),nullptr,log);glDeleteProgram(p);throw std::runtime_error(log);}return p;}
const char* worldVS=R"(#version 330 core
layout(location=0) in vec3 aPos;layout(location=1) in vec3 aNormal;layout(location=2) in vec3 aColor;layout(location=3) in float aMat;
uniform mat4 vp;uniform mat4 lightVP;out vec3 normal;out vec3 color;out vec3 world;out vec4 lightPos;flat out int mat;
void main(){gl_Position=vp*vec4(aPos,1);normal=aNormal;color=aColor;world=aPos;lightPos=lightVP*vec4(aPos,1);mat=int(aMat+.5);}
)";
const char* worldFS=R"(#version 330 core
in vec3 normal;in vec3 color;in vec3 world;in vec4 lightPos;flat in int mat;
uniform vec3 eye;uniform vec3 sun;uniform sampler2D shadowMap;uniform bool shadows;uniform float time;out vec4 frag;
float hash(vec2 p){return fract(sin(dot(p,vec2(127.1,311.7)))*43758.5453);}
float shade(vec3 n){if(!shadows)return 1.0;vec3 p=lightPos.xyz/lightPos.w*.5+.5;if(any(lessThan(p,vec3(0)))||any(greaterThan(p,vec3(1))))return 1.0;float bias=max(.0006,.002*(1.0-dot(n,sun)));vec2 texel=1.0/vec2(textureSize(shadowMap,0));float sum=0.0;for(int x=-1;x<=1;x++)for(int y=-1;y<=1;y++)sum+=p.z-bias<=texture(shadowMap,p.xy+vec2(x,y)*texel).r?1.0:0.0;return sum/9.0;}
void main(){vec3 n=normalize(normal);vec2 uv=abs(n.y)>.5?world.xz:(abs(n.x)>.5?world.zy:world.xy);vec2 pixel=floor(uv*16.0);float grain=hash(pixel);float coarse=hash(floor(uv*4.0));vec3 base=color;
if(mat==1 && abs(n.y)<.5){float cap=.72+hash(vec2(floor(uv.x*16.0),floor(uv.y)))*.16;base=fract(world.y)>cap?color:vec3(.45,.29,.16);}
if(mat==3){float vein=step(.84,hash(floor(uv*5.0)));base=mix(base,vec3(.30,.32,.35),vein*.28);}
if(mat==6){float stripes=hash(vec2(floor(uv.x*9.0),floor(uv.y*.5)));base*=.75+stripes*.35;}
base*=.85+.22*grain+.10*coarse;
float direct=max(dot(n,sun),0.0);float shadow=shade(n);vec3 ambient=mix(vec3(.27,.30,.37),vec3(.57,.65,.72),n.y*.5+.5);vec3 lit=base*(ambient+vec3(1.0,.91,.74)*direct*.85*shadow);
if(mat==5){float wave=sin(world.x*1.7+world.z*.8+time*2.1)*sin(world.z*1.3-time*1.6);vec3 view=normalize(eye-world);float fresnel=pow(1.0-max(dot(view,n),0.0),3.0);lit=mix(vec3(.06,.28,.43),vec3(.54,.76,.86),.18+fresnel*.65+wave*.035);lit*=.72+.28*shadow;}
float fog=1.0-exp(-length(world-eye)*.006);frag=vec4(mix(lit,vec3(.62,.77,.88),fog),1.0);}
)";
const char* depthVS=R"(#version 330 core
layout(location=0) in vec3 aPos;uniform mat4 vp;void main(){gl_Position=vp*vec4(aPos,1);}
)";
const char* depthFS=R"(#version 330 core
void main(){}
)";
const char* hudVS=R"(#version 330 core
layout(location=0) in vec2 aPos;layout(location=1) in vec4 aColor;uniform vec2 size;out vec4 color;void main(){gl_Position=vec4(aPos.x/size.x*2.0-1.0,1.0-aPos.y/size.y*2.0,0,1);color=aColor;}
)";
const char* hudFS=R"(#version 330 core
in vec4 color;out vec4 frag;void main(){frag=color;}
)";
void matrix(GLuint p,const char* name,const glm::mat4& m){glUniformMatrix4fv(glGetUniformLocation(p,name),1,GL_FALSE,glm::value_ptr(m));}
struct Shadow {GLuint fbo=0,texture=0;bool ready=false;glm::mat4 vp{1};
    void init(){glGenFramebuffers(1,&fbo);glGenTextures(1,&texture);glBindTexture(GL_TEXTURE_2D,texture);glTexImage2D(GL_TEXTURE_2D,0,GL_DEPTH_COMPONENT24,shadowSize,shadowSize,0,GL_DEPTH_COMPONENT,GL_FLOAT,nullptr);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);glBindFramebuffer(GL_FRAMEBUFFER,fbo);glFramebufferTexture2D(GL_FRAMEBUFFER,GL_DEPTH_ATTACHMENT,GL_TEXTURE_2D,texture,0);glDrawBuffer(GL_NONE);glReadBuffer(GL_NONE);ready=glCheckFramebufferStatus(GL_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE;glBindFramebuffer(GL_FRAMEBUFFER,0);}
    void release(){glDeleteFramebuffers(1,&fbo);glDeleteTextures(1,&texture);}
    void render(GLuint p,Key center,const std::map<Key,Resident>& chunks){glm::vec3 target{float(center.x*N+N/2),30.f,float(center.z*N+N/2)};vp=glm::ortho(-120.f,120.f,-120.f,120.f,1.f,350.f)*glm::lookAt(target+sun*160.f,target,glm::vec3(0,1,0));glBindFramebuffer(GL_FRAMEBUFFER,fbo);glViewport(0,0,shadowSize,shadowSize);glClear(GL_DEPTH_BUFFER_BIT);glPolygonMode(GL_FRONT_AND_BACK,GL_FILL);glEnable(GL_POLYGON_OFFSET_FILL);glPolygonOffset(1.5f,2.f);glUseProgram(p);matrix(p,"vp",vp);for(auto& kv:chunks){glBindVertexArray(kv.second.gpu.vao);glDrawArrays(GL_TRIANGLES,0,kv.second.gpu.count);}glDisable(GL_POLYGON_OFFSET_FILL);glBindFramebuffer(GL_FRAMEBUFFER,0);}
};
bool visible(Key k,const glm::mat4& vp){bool outside[6]={true,true,true,true,true,true};for(int x:{0,N})for(int y:{0,H})for(int z:{0,N}){auto p=vp*glm::vec4(k.x*N+x,y,k.z*N+z,1);bool o[6]={p.x< -p.w,p.x>p.w,p.y< -p.w,p.y>p.w,p.z< -p.w,p.z>p.w};for(int i=0;i<6;++i)outside[i]=outside[i]&&o[i];}for(bool o:outside)if(o)return false;return true;}
struct Camera {glm::vec3 pos{8,58,8};float yaw=-90,pitch=-30;double lastX=0,lastY=0;bool first=true;glm::vec3 front()const{return glm::normalize(glm::vec3(std::cos(glm::radians(yaw))*std::cos(glm::radians(pitch)),std::sin(glm::radians(pitch)),std::sin(glm::radians(yaw))*std::cos(glm::radians(pitch))));}};
void mouse(GLFWwindow* win,double x,double y){auto& c=*static_cast<Camera*>(glfwGetWindowUserPointer(win));if(c.first){c.lastX=x;c.lastY=y;c.first=false;}c.yaw+=float(x-c.lastX)*.12f;c.pitch=std::clamp(c.pitch+float(c.lastY-y)*.12f,-89.f,89.f);c.lastX=x;c.lastY=y;}
bool near(Key a,Key b){return std::abs(a.x-b.x)<=radius&&std::abs(a.z-b.z)<=radius;}
struct Batch{std::vector<Key> keys;std::vector<BuiltChunk> built;std::uint64_t revision;double ms;};
// A dependency-free 5x7 bitmap HUD. Rectangles are batched into one draw call.
const std::map<char,std::array<unsigned char,7>> font={
{'A',{14,17,17,31,17,17,17}},{'B',{30,17,17,30,17,17,30}},{'C',{14,17,16,16,16,17,14}},{'D',{30,17,17,17,17,17,30}},{'E',{31,16,16,30,16,16,31}},{'F',{31,16,16,30,16,16,16}},{'G',{14,17,16,23,17,17,15}},{'H',{17,17,17,31,17,17,17}},{'I',{31,4,4,4,4,4,31}},{'J',{7,2,2,2,18,18,12}},{'K',{17,18,20,24,20,18,17}},{'L',{16,16,16,16,16,16,31}},{'M',{17,27,21,21,17,17,17}},{'N',{17,25,21,19,17,17,17}},{'O',{14,17,17,17,17,17,14}},{'P',{30,17,17,30,16,16,16}},{'Q',{14,17,17,17,21,18,13}},{'R',{30,17,17,30,20,18,17}},{'S',{15,16,16,14,1,1,30}},{'T',{31,4,4,4,4,4,4}},{'U',{17,17,17,17,17,17,14}},{'V',{17,17,17,17,17,10,4}},{'W',{17,17,17,21,21,21,10}},{'X',{17,17,10,4,10,17,17}},{'Y',{17,17,10,4,4,4,4}},{'Z',{31,1,2,4,8,16,31}},
{'0',{14,17,19,21,25,17,14}},{'1',{4,12,4,4,4,4,14}},{'2',{14,17,1,2,4,8,31}},{'3',{30,1,1,14,1,1,30}},{'4',{2,6,10,18,31,2,2}},{'5',{31,16,16,30,1,1,30}},{'6',{14,16,16,30,17,17,14}},{'7',{31,1,2,4,8,8,8}},{'8',{14,17,17,14,17,17,14}},{'9',{14,17,17,15,1,1,14}},{'.',{0,0,0,0,0,12,12}},{':',{0,12,12,0,12,12,0}},{'-',{0,0,0,31,0,0,0}},{'/',{1,2,2,4,8,8,16}},{'+',{0,4,4,31,4,4,0}},{'[',{14,8,8,8,8,8,14}},{']',{14,2,2,2,2,2,14}}};
struct HudVertex {float x,y,r,g,b,a;};
struct Hud {GLuint vao=0,vbo=0,p=0;std::vector<HudVertex> v;
    void init(){p=program(hudVS,hudFS);glGenVertexArrays(1,&vao);glGenBuffers(1,&vbo);glBindVertexArray(vao);glBindBuffer(GL_ARRAY_BUFFER,vbo);glEnableVertexAttribArray(0);glVertexAttribPointer(0,2,GL_FLOAT,GL_FALSE,sizeof(HudVertex),nullptr);glEnableVertexAttribArray(1);glVertexAttribPointer(1,4,GL_FLOAT,GL_FALSE,sizeof(HudVertex),reinterpret_cast<void*>(2*sizeof(float)));}
    void rect(float x,float y,float w,float h,glm::vec4 c){for(auto q:std::array<glm::vec2,6>{glm::vec2(x,y),{x+w,y},{x+w,y+h},{x,y},{x+w,y+h},{x,y+h}})v.push_back({q.x,q.y,c.r,c.g,c.b,c.a});}
    void text(float x,float y,const std::string& s,float scale,glm::vec4 c){for(char ch:s){auto it=font.find(ch);if(it!=font.end())for(int r=0;r<7;++r)for(int col=0;col<5;++col)if(it->second[r]&(1<<(4-col)))rect(x+col*scale,y+r*scale,scale,scale,c);x+=6*scale;}}
    void draw(int w,int h){glDisable(GL_DEPTH_TEST);glDisable(GL_CULL_FACE);glPolygonMode(GL_FRONT_AND_BACK,GL_FILL);glEnable(GL_BLEND);glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);glUseProgram(p);glUniform2f(glGetUniformLocation(p,"size"),float(w),float(h));glBindVertexArray(vao);glBindBuffer(GL_ARRAY_BUFFER,vbo);glBufferData(GL_ARRAY_BUFFER,v.size()*sizeof(HudVertex),v.data(),GL_STREAM_DRAW);glDrawArrays(GL_TRIANGLES,0,GLsizei(v.size()));glDisable(GL_BLEND);glEnable(GL_DEPTH_TEST);glEnable(GL_CULL_FACE);v.clear();}
    void release(){glDeleteProgram(p);glDeleteVertexArrays(1,&vao);glDeleteBuffers(1,&vbo);}
};
const char* matName(int m){const char* names[]={"AIR","GRASS","DIRT","STONE","SAND","WATER","WOOD","LEAVES","SNOW"};return names[m];}
const char* biomeName(Biome b){switch(b){case Biome::Forest:return "FOREST";case Biome::Desert:return "DESERT";case Biome::Mountains:return "MOUNTAINS";default:return "PLAINS";}}
std::string decimal(double x,int precision=1){std::ostringstream s;s<<std::fixed<<std::setprecision(precision)<<x;return s.str();}
}
int main(int argc,char** argv){
    bool smoke=argc>1&&std::string(argv[1])=="--smoke";
    if(!glfwInit()){std::cerr<<"GLFW initialization failed. A graphical desktop is required.\n";return 1;}
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR,3);glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR,3);glfwWindowHint(GLFW_OPENGL_PROFILE,GLFW_OPENGL_CORE_PROFILE);glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT,GL_TRUE);
    if(smoke)glfwWindowHint(GLFW_VISIBLE,GLFW_FALSE);
    auto* win=glfwCreateWindow(1280,800,"TerraForge V2",nullptr,nullptr);if(!win){std::cerr<<"Could not create OpenGL 3.3 window.\n";glfwTerminate();return 1;}
    glfwMakeContextCurrent(win);glfwSwapInterval(smoke?0:1);Camera cam;glfwSetWindowUserPointer(win,&cam);glfwSetCursorPosCallback(win,mouse);if(!smoke)glfwSetInputMode(win,GLFW_CURSOR,GLFW_CURSOR_DISABLED);
    GLuint p=0,depth=0;Hud hud;Shadow shadow;
    try{p=program(worldVS,worldFS);depth=program(depthVS,depthFS);hud.init();shadow.init();}catch(const std::exception& e){std::cerr<<e.what()<<'\n';glfwDestroyWindow(win);glfwTerminate();return 1;}
    if(!shadow.ready)std::cerr<<"Shadow framebuffer unavailable; shadows disabled.\n";
    glEnable(GL_DEPTH_TEST);glEnable(GL_CULL_FACE);glClearColor(.62f,.77f,.88f,1);
    std::map<Key,Resident> chunks;Edits edits;std::future<Batch> pending;std::uint64_t revision=0;bool greedy=true,culling=true,wire=false,shadows=shadow.ready,showHud=true,vsync=true,dirtyShadow=true;std::map<int,bool> prev;bool prevL=false,prevR=false;int selected=Grass;
    auto pressed=[&](int k){return glfwGetKey(win,k)==GLFW_PRESS;};
    auto edge=[&](int k){bool n=pressed(k),fire=n&&!prev[k];prev[k]=n;return fire;};
    auto sample=[&](Cell c)->std::uint8_t{if(c.y<0||c.y>=H)return Air;auto k=chunkKey(c.x,c.z);auto it=chunks.find(k);if(it==chunks.end())return Air;return it->second.chunk.get(c.x-k.x*N,c.y,c.z-k.z*N);};
    auto edit=[&](Cell cell,std::uint8_t mat){if(cell.y<0||cell.y>=H||!chunks.count(chunkKey(cell.x,cell.z)))return;edits[cell]=mat;++revision;for(auto k:affectedChunks(cell)){auto it=chunks.find(k);if(it!=chunks.end()){applyEdits(it->second.chunk,edits);auto m=mesh(it->second.chunk,greedy);destroy(it->second.gpu);it->second.gpu=upload(m);}}dirtyShadow=true;};
    double last=glfwGetTime(),report=last,fps=0,ms=0,batchMs=0;int frames=0;std::deque<float> history;Key lastCenter{99999,99999};int smokeFrames=0;bool smokeOK=false;
    while(!glfwWindowShouldClose(win)){
        glfwPollEvents();double now=glfwGetTime();double elapsed=now-last;float dt=float(std::min(elapsed,.1));last=now;history.push_back(float(elapsed*1000));if(history.size()>120)history.pop_front();
        if(pressed(GLFW_KEY_ESCAPE))glfwSetWindowShouldClose(win,1);
        if(edge(GLFW_KEY_G)){greedy=!greedy;++revision;for(auto& kv:chunks)destroy(kv.second.gpu);chunks.clear();dirtyShadow=true;}
        if(edge(GLFW_KEY_C))culling=!culling;if(edge(GLFW_KEY_F))wire=!wire;if(edge(GLFW_KEY_H))showHud=!showHud;if(edge(GLFW_KEY_J)){shadows=!shadows&&shadow.ready;dirtyShadow=true;}if(edge(GLFW_KEY_V)){vsync=!vsync;glfwSwapInterval(vsync?1:0);}
        for(int i=1;i<=4;++i)if(edge(GLFW_KEY_0+i))selected=i;if(edge(GLFW_KEY_5))selected=Wood;if(edge(GLFW_KEY_6))selected=Leaves;
        float speed=(pressed(GLFW_KEY_LEFT_SHIFT)?50.f:17.f)*dt;auto front=cam.front();auto right=glm::normalize(glm::cross(front,glm::vec3(0,1,0)));
        if(pressed(GLFW_KEY_W))cam.pos+=front*speed;if(pressed(GLFW_KEY_S))cam.pos-=front*speed;if(pressed(GLFW_KEY_A))cam.pos-=right*speed;if(pressed(GLFW_KEY_D))cam.pos+=right*speed;if(pressed(GLFW_KEY_E))cam.pos.y+=speed;if(pressed(GLFW_KEY_Q))cam.pos.y-=speed;
        Key center{int(std::floor(cam.pos.x/N)),int(std::floor(cam.pos.z/N))};if(!(center==lastCenter)){lastCenter=center;dirtyShadow=true;}
        for(auto it=chunks.begin();it!=chunks.end();){if(!near(it->first,center)){destroy(it->second.gpu);it=chunks.erase(it);dirtyShadow=true;}else ++it;}
        if(pending.valid()&&pending.wait_for(std::chrono::seconds(0))==std::future_status::ready){auto b=pending.get();batchMs=b.ms;if(b.revision==revision)for(size_t i=0;i<b.keys.size();++i)if(near(b.keys[i],center)&&!chunks.count(b.keys[i])){auto& item=b.built[i];chunks.emplace(b.keys[i],Resident{std::move(item.chunk),upload(item.geometry)});dirtyShadow=true;}}
        auto hit=raycast({cam.pos.x,cam.pos.y,cam.pos.z},{front.x,front.y,front.z},10,sample);
        bool l=glfwGetMouseButton(win,GLFW_MOUSE_BUTTON_LEFT)==GLFW_PRESS,r=glfwGetMouseButton(win,GLFW_MOUSE_BUTTON_RIGHT)==GLFW_PRESS;
        if(hit){if(l&&!prevL)edit(hit->block,Air);else if(r&&!prevR&&hit->hasPrevious){Cell pcell=hit->previous;Cell eyeCell{int(std::floor(cam.pos.x)),int(std::floor(cam.pos.y)),int(std::floor(cam.pos.z))};if(!(pcell==eyeCell))edit(pcell,std::uint8_t(selected));}}prevL=l;prevR=r;
        if(!pending.valid()){
            std::vector<Key> missing;for(int x=-radius;x<=radius;++x)for(int z=-radius;z<=radius;++z){Key k{center.x+x,center.z+z};if(!chunks.count(k))missing.push_back(k);}
            std::sort(missing.begin(),missing.end(),[&](Key a,Key b){auto dist=[&](Key k){int x=k.x-center.x,z=k.z-center.z;return x*x+z*z;};return dist(a)<dist(b);});if(missing.size()>8)missing.resize(8);
            if(!missing.empty())pending=std::async(std::launch::async,[keys=std::move(missing),greedy,revision,edits]{auto start=std::chrono::steady_clock::now();auto b=buildWorldBatch(keys,greedy,std::max(1u,std::min(4u,std::thread::hardware_concurrency())),42,edits);return Batch{keys,std::move(b),revision,std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count()};});
        }
        int w,h;glfwGetFramebufferSize(win,&w,&h);if(w==0||h==0){glfwWaitEventsTimeout(.05);continue;}
        if(shadows&&dirtyShadow){shadow.render(depth,center,chunks);dirtyShadow=false;}
        glViewport(0,0,w,h);glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);glPolygonMode(GL_FRONT_AND_BACK,wire?GL_LINE:GL_FILL);auto vp=glm::perspective(glm::radians(65.f),float(w)/h,.1f,280.f)*glm::lookAt(cam.pos,cam.pos+front,glm::vec3(0,1,0));
        glUseProgram(p);matrix(p,"vp",vp);matrix(p,"lightVP",shadow.vp);glUniform3fv(glGetUniformLocation(p,"eye"),1,glm::value_ptr(cam.pos));glUniform3fv(glGetUniformLocation(p,"sun"),1,glm::value_ptr(sun));glUniform1f(glGetUniformLocation(p,"time"),float(now));glUniform1i(glGetUniformLocation(p,"shadows"),shadows);glActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,shadow.texture);glUniform1i(glGetUniformLocation(p,"shadowMap"),0);
        int drawn=0;std::uint64_t tris=0,bytes=0;for(auto& kv:chunks){auto& g=kv.second.gpu;bytes+=std::uint64_t(g.count)*sizeof(Vertex);if(culling&&!visible(kv.first,vp))continue;glBindVertexArray(g.vao);glDrawArrays(GL_TRIANGLES,0,g.count);++drawn;tris+=g.count/3;}
        ++frames;if(now-report>.5){fps=frames/(now-report);ms=1000/fps;std::ostringstream title;title<<"TerraForge V2 | "<<int(fps)<<" FPS | "<<decimal(ms)<<" ms | chunks "<<drawn<<'/'<<chunks.size()<<" | tris "<<tris;glfwSetWindowTitle(win,title.str().c_str());report=now;frames=0;}
        // Use framebuffer-relative pixel scaling for Retina and standard displays.
        float sc=std::max(1.f,std::min(float(w)/1000.f,float(h)/650.f));auto ink=glm::vec4(.90,.96,.98,1),accent=glm::vec4(.36,.90,.73,1),muted=glm::vec4(.64,.73,.79,1);auto text=[&](float x,float y,const std::string& s,glm::vec4 col){hud.text(x*sc,y*sc,s,1.45f*sc,col);};
        if(showHud){hud.rect(12*sc,12*sc,320*sc,248*sc,{.035,.075,.10,.86});hud.rect(12*sc,12*sc,320*sc,3*sc,accent);text(24,25,"TERRAFORGE V2 / ENGINE",accent);text(24,47,"FPS "+decimal(fps,0)+"   FRAME "+decimal(ms)+" MS",ink);text(24,66,"CHUNKS "+std::to_string(drawn)+" / "+std::to_string(chunks.size()),ink);text(24,85,"TRIANGLES "+std::to_string(tris),ink);text(24,104,"VBO "+decimal(bytes/1048576.0,2)+" MIB",ink);text(24,123,"BATCH "+decimal(batchMs)+" MS   EDITS "+std::to_string(edits.size()),ink);text(24,142,std::string(greedy?"GREEDY":"FACE ONLY")+"  CULL "+(culling?"ON":"OFF")+"  SHADOW "+(shadows?"ON":"OFF"),muted);text(24,161,std::string("BIOME ")+biomeName(biomeAt(int(std::floor(cam.pos.x)),int(std::floor(cam.pos.z)))),muted);text(24,180,"FRAME HISTORY / 33 MS SCALE",muted);hud.rect(24*sc,197*sc,288*sc,43*sc,{.015,.03,.045,.85});for(size_t i=0;i<history.size();++i){float bar=std::clamp(history[i]/33.3f,0.f,1.f)*41*sc;hud.rect((24+i*2.4f)*sc,239*sc-bar,2*sc,bar,history[i]>33.3f?glm::vec4(.95,.55,.30,1):accent);}}
        auto aim=hit?accent:ink;hud.rect(w*.5f-8*sc,h*.5f-sc,16*sc,2*sc,aim);hud.rect(w*.5f-sc,h*.5f-8*sc,2*sc,16*sc,aim);
        float bottom=float(h)/sc-53;hud.rect(12*sc,(bottom-7)*sc,510*sc,48*sc,{.035,.075,.10,.82});text(22,bottom,std::string("BLOCK ")+matName(selected)+" [1-6]  LMB BREAK / RMB PLACE",ink);text(22,bottom+19,"G MESH  C CULL  J SHADOW  F WIRE  H HUD  V VSYNC",muted);hud.draw(w,h);
        glfwSwapBuffers(win);
        if(smoke){++smokeFrames;if(chunks.size()==81&&smokeFrames>10){smokeOK=glGetError()==GL_NO_ERROR;break;}if(now>35){std::cerr<<"Smoke test timed out\n";break;}}
    }
    if(pending.valid())pending.wait();for(auto& kv:chunks)destroy(kv.second.gpu);hud.release();shadow.release();glDeleteProgram(p);glDeleteProgram(depth);glfwDestroyWindow(win);glfwTerminate();if(smoke){std::cout<<(smokeOK?"Viewer smoke test passed\n":"Viewer smoke test failed\n");return smokeOK?0:1;}return 0;
}
