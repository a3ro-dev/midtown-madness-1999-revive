#include <vulkan/vulkan.h>
#include <unistd.h>
#include <sys/mman.h>
#include <fcntl.h>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <fstream>
#include <vector>
#include <algorithm>
#include <cmath>
using namespace std;
using U=uint32_t;
constexpr U N=384*216;
struct Frame {U request,done;float camera[16];U rgba[N],refl[N],uv[N];char car[16];float pose[17][12];U count;};
#define CHECK(expr) do { VkResult r=(expr); if (r!=VK_SUCCESS){fprintf(stderr,"%s failed (%d)\n",#expr,r);exit(1);} }while(0)
VkDevice device;
VkPhysicalDevice gpu;
VkQueue queue;
VkCommandBuffer cmd;
#define EXT(name) PFN_vk##name name
EXT(CreateAccelerationStructureKHR);
EXT(GetAccelerationStructureBuildSizesKHR);
EXT(CmdBuildAccelerationStructuresKHR);
EXT(GetAccelerationStructureDeviceAddressKHR);
struct Buffer{
 VkBuffer handle;VkDeviceMemory mem;VkDeviceAddress address;void* data;size_t size;
 Buffer(size_t n,VkBufferUsageFlags usage):size(n){
  VkBufferCreateInfo b{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};b.size=n;b.usage=usage|VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT;
  CHECK(vkCreateBuffer(device,&b,nullptr,&handle));
  VkMemoryRequirements req;vkGetBufferMemoryRequirements(device,handle,&req);
  VkPhysicalDeviceMemoryProperties props;vkGetPhysicalDeviceMemoryProperties(gpu,&props);
  U flags=VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
  U idx=0;while(idx<props.memoryTypeCount && (!(req.memoryTypeBits&(1u<<idx)) || (props.memoryTypes[idx].propertyFlags&flags)!=flags))idx++;
  if(idx==props.memoryTypeCount)exit(2);
  VkMemoryAllocateFlagsInfo f{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO};f.flags=VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT;
  VkMemoryAllocateInfo a{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,&f,req.size,idx};
  CHECK(vkAllocateMemory(device,&a,nullptr,&mem));CHECK(vkBindBufferMemory(device,handle,mem,0));CHECK(vkMapMemory(device,mem,0,n,0,&data));
  VkBufferDeviceAddressInfo ai{VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO,nullptr,handle};
  address=vkGetBufferDeviceAddress(device,&ai);
 }
};
void begin(){
 CHECK(vkResetCommandBuffer(cmd,0));VkCommandBufferBeginInfo b{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
 CHECK(vkBeginCommandBuffer(cmd,&b));
}
void submit(){
 CHECK(vkEndCommandBuffer(cmd));VkSubmitInfo s{VK_STRUCTURE_TYPE_SUBMIT_INFO};s.commandBufferCount=1;s.pCommandBuffers=&cmd;
 CHECK(vkQueueSubmit(queue,1,&s,VK_NULL_HANDLE));CHECK(vkQueueWaitIdle(queue));
}
U alignment;
VkAccelerationStructureBuildGeometryInfoKHR sceneBuild{};
void recordScene(U count){
 VkAccelerationStructureBuildRangeInfoKHR range{count};auto ptr=&range;
 CmdBuildAccelerationStructuresKHR(cmd,1,&sceneBuild,&ptr);
 VkMemoryBarrier barrier{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
 barrier.srcAccessMask=VK_ACCESS_ACCELERATION_STRUCTURE_WRITE_BIT_KHR;
 barrier.dstAccessMask=VK_ACCESS_ACCELERATION_STRUCTURE_READ_BIT_KHR;
 vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_ACCELERATION_STRUCTURE_BUILD_BIT_KHR,
     VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,0,1,&barrier,0,nullptr,0,nullptr);
}
VkAccelerationStructureKHR build(VkAccelerationStructureGeometryKHR &geom,U count,VkAccelerationStructureTypeKHR type){
 VkAccelerationStructureBuildGeometryInfoKHR b{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR};
 b.type=type;b.geometryCount=1;b.pGeometries=&geom;b.flags=VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR;
 VkAccelerationStructureBuildSizesInfoKHR sizes{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR};
 GetAccelerationStructureBuildSizesKHR(device,VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR,&b,&count,&sizes);
 Buffer storage(sizes.accelerationStructureSize,VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT_KHR);
 Buffer scratch(sizes.buildScratchSize+alignment,VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
 VkAccelerationStructureCreateInfoKHR ci{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_CREATE_INFO_KHR};
 ci.buffer=storage.handle;ci.size=storage.size;ci.type=type;
 CHECK(CreateAccelerationStructureKHR(device,&ci,nullptr,&b.dstAccelerationStructure));
 b.scratchData.deviceAddress=(scratch.address+alignment-1)&~VkDeviceAddress(alignment-1);
 VkAccelerationStructureBuildRangeInfoKHR range{count};auto ptr=&range;
 if(type==VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR){sceneBuild=b;return b.dstAccelerationStructure;}
 begin();CmdBuildAccelerationStructuresKHR(cmd,1,&b,&ptr);submit();return b.dstAccelerationStructure;
}
vector<U> readFile(const char* name){
 ifstream f(name,ios::binary|ios::ate);auto bytes=f.tellg();if(bytes<=0||bytes%4)exit(3);
 vector<U> out(bytes/4);f.seekg(0);if(!f.read((char*)out.data(),bytes))exit(4);return out;
}
int main(int argc,char**){
 setbuf(stdout,nullptr);
 VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};app.apiVersion=VK_API_VERSION_1_2;
 VkInstanceCreateInfo instanceInfo{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};instanceInfo.pApplicationInfo=&app;
 VkInstance instance;CHECK(vkCreateInstance(&instanceInfo,nullptr,&instance));
 U count=1;CHECK(vkEnumeratePhysicalDevices(instance,&count,&gpu));
 VkPhysicalDeviceAccelerationStructurePropertiesKHR asp{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_PROPERTIES_KHR};
 VkPhysicalDeviceProperties2 props{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2,&asp};vkGetPhysicalDeviceProperties2(gpu,&props);
 alignment=asp.minAccelerationStructureScratchOffsetAlignment;
 printf("%s, VK_KHR_ray_query\n",props.properties.deviceName);
 U nq=0;vkGetPhysicalDeviceQueueFamilyProperties(gpu,&nq,nullptr);vector<VkQueueFamilyProperties> qs(nq);vkGetPhysicalDeviceQueueFamilyProperties(gpu,&nq,qs.data());
 U family=0;while(family<nq&&!(qs[family].queueFlags&VK_QUEUE_COMPUTE_BIT))family++;
 if(family==nq)return 2;
 float priority=1;VkDeviceQueueCreateInfo qi{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,nullptr,0,family,1,&priority};
 VkPhysicalDeviceBufferDeviceAddressFeatures address{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_BUFFER_DEVICE_ADDRESS_FEATURES,nullptr,VK_TRUE};
 VkPhysicalDeviceAccelerationStructureFeaturesKHR accel{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR,&address,VK_TRUE};
 VkPhysicalDeviceRayQueryFeaturesKHR ray{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_QUERY_FEATURES_KHR,&accel,VK_TRUE};
 const char* extensions[]={"VK_KHR_acceleration_structure","VK_KHR_ray_query","VK_KHR_deferred_host_operations"};
 VkDeviceCreateInfo dc{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,&ray};dc.queueCreateInfoCount=1;dc.pQueueCreateInfos=&qi;dc.enabledExtensionCount=3;dc.ppEnabledExtensionNames=extensions;
 CHECK(vkCreateDevice(gpu,&dc,nullptr,&device));vkGetDeviceQueue(device,family,0,&queue);
#define LOAD(name) name=(PFN_vk##name)vkGetDeviceProcAddr(device,"vk"#name);if(!name)return 3
 LOAD(CreateAccelerationStructureKHR);LOAD(CmdBuildAccelerationStructuresKHR);LOAD(GetAccelerationStructureBuildSizesKHR);LOAD(GetAccelerationStructureDeviceAddressKHR);
 VkCommandPoolCreateInfo pci{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,nullptr,VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT,family};
 VkCommandPool pool;CHECK(vkCreateCommandPool(device,&pci,nullptr,&pool));
 VkCommandBufferAllocateInfo cai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,nullptr,pool,VK_COMMAND_BUFFER_LEVEL_PRIMARY,1};CHECK(vkAllocateCommandBuffers(device,&cai,&cmd));
 auto raw=readFile("chicago.xyz");
 if(raw.empty() || raw.size()%9)return 6;
 struct Model {char name[16];U count,offset; VkDeviceAddress address;};
 vector<Model> models;
 auto cars=readFile("cars.xyz");
 for(size_t i=0;i<cars.size();){
   if(cars.size()-i<5)return 7;
   Model m{};memcpy(m.name,&cars[i],16);m.name[15]=0;m.count=cars[i+4];i+=5;
   if(!m.count || m.count>100000 || cars.size()-i<m.count*9)return 7;
   m.offset=raw.size();if(m.offset>0xffffff)return 7;
   raw.insert(raw.end(),cars.begin()+i,cars.begin()+i+m.count*9);
   models.push_back(m);i+=m.count*9;
 }
 constexpr U input=VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR;
 Buffer verts(raw.size()*4,input|VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);memcpy(verts.data,raw.data(),verts.size);
 VkAccelerationStructureGeometryKHR geo{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR};geo.geometryType=VK_GEOMETRY_TYPE_TRIANGLES_KHR;geo.flags=VK_GEOMETRY_OPAQUE_BIT_KHR;
 auto &tri=geo.geometry.triangles;tri.sType=VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_TRIANGLES_DATA_KHR;
 tri.vertexFormat=VK_FORMAT_R32G32B32_SFLOAT;tri.vertexData.deviceAddress=verts.address;tri.vertexStride=12;tri.maxVertex=raw.size()/3-1;tri.indexType=VK_INDEX_TYPE_NONE_KHR;
 auto blas=build(geo,models.front().offset/9,VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR);
 VkAccelerationStructureDeviceAddressInfoKHR ai{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_DEVICE_ADDRESS_INFO_KHR,nullptr,blas};
 VkAccelerationStructureInstanceKHR inst{};for(int k=0;k<3;k++)inst.transform.matrix[k][k]=1;
 inst.mask=255;inst.accelerationStructureReference=GetAccelerationStructureDeviceAddressKHR(device,&ai);
 for(auto &m:models){
   tri.vertexData.deviceAddress=verts.address+m.offset*4;
   tri.maxVertex=m.count*3-1;
   ai.accelerationStructure=build(geo,m.count,VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR);
   m.address=GetAccelerationStructureDeviceAddressKHR(device,&ai);
 }
 Buffer instances(18*sizeof inst,input);
 auto objects=(VkAccelerationStructureInstanceKHR*)instances.data;
 objects[0]=inst;
 geo.geometryType=VK_GEOMETRY_TYPE_INSTANCES_KHR;geo.geometry.instances={VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_INSTANCES_DATA_KHR,nullptr,VK_FALSE,{instances.address}};
 auto tlas=build(geo,18,VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR);
 Buffer image(N*12,VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
 VkDescriptorSetLayoutBinding binds[3]{};for(U i=0;i<3;i++)binds[i]={i,i?VK_DESCRIPTOR_TYPE_STORAGE_BUFFER:VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR,1,VK_SHADER_STAGE_COMPUTE_BIT};
 VkDescriptorSetLayoutCreateInfo dsl{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,nullptr,0,3,binds};
 VkDescriptorSetLayout layout;CHECK(vkCreateDescriptorSetLayout(device,&dsl,nullptr,&layout));
 VkDescriptorPoolSize ps[]={{binds[0].descriptorType,1},{binds[1].descriptorType,2}};
 VkDescriptorPoolCreateInfo dpci{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,nullptr,0,1,2,ps};
 VkDescriptorPool dp;CHECK(vkCreateDescriptorPool(device,&dpci,nullptr,&dp));
 VkDescriptorSetAllocateInfo dsai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,nullptr,dp,1,&layout};
 VkDescriptorSet ds;CHECK(vkAllocateDescriptorSets(device,&dsai,&ds));
 VkWriteDescriptorSetAccelerationStructureKHR asWrite{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET_ACCELERATION_STRUCTURE_KHR,nullptr,1,&tlas};
 VkDescriptorBufferInfo bi[]={{verts.handle,0,verts.size},{image.handle,0,image.size}};
 VkWriteDescriptorSet writes[3]{};for(U i=0;i<3;i++){
 writes[i]={VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,i?nullptr:&asWrite,ds,i,0,1,binds[i].descriptorType,nullptr,i?&bi[i-1]:nullptr};}
 vkUpdateDescriptorSets(device,3,writes,0,nullptr);
 VkPushConstantRange range{VK_SHADER_STAGE_COMPUTE_BIT,0,64};
 VkPipelineLayoutCreateInfo plc{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,nullptr,0,1,&layout,1,&range};
 VkPipelineLayout pl;CHECK(vkCreatePipelineLayout(device,&plc,nullptr,&pl));
 auto spv=readFile("lighting.spv");VkShaderModuleCreateInfo sm{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,nullptr,0,spv.size()*4,spv.data()};
 VkShaderModule module;CHECK(vkCreateShaderModule(device,&sm,nullptr,&module));
 VkComputePipelineCreateInfo pc{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
 pc.stage={VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,nullptr,0,VK_SHADER_STAGE_COMPUTE_BIT,module,"main"};pc.layout=pl;
 VkPipeline pipeline;CHECK(vkCreateComputePipelines(device,VK_NULL_HANDLE,1,&pc,nullptr,&pipeline));
 int fd=open("remix/scene3.bin",O_CREAT|O_RDWR,0600);if(fd<0||ftruncate(fd,sizeof(Frame)))return 4;
 auto frame=(Frame*)mmap(0,sizeof(Frame),PROT_READ|PROT_WRITE,MAP_SHARED,fd,0);
 if(frame==MAP_FAILED)return 5;
 memset(frame,0,sizeof(Frame));
 printf("Ready: %zu city triangles\n",size_t(models.front().offset/9));
 if(argc>1){float sample[]={1,0,0,1,0,1,0,1.77,0,0,1,0,10,3,415,0};memcpy(frame->camera,sample,64);frame->request=1;}
 for(;;){
 U req=__atomic_load_n(&frame->request,__ATOMIC_ACQUIRE);
 if(req==frame->done){usleep(300);continue;}
 float camera[16];memcpy(camera,frame->camera,64);
 U active=1;
 for(U i=0;i<min(frame->count,17u);i++){
   // The NPC bridge supplies poses but no model names. Use a compact traffic proxy.
   const char *name=i?"vacompact":frame->car;
   for(auto &m:models)if(!strncmp(m.name,name,16)){
     auto &obj=objects[active];obj=inst;
     obj.instanceCustomIndex=m.offset;obj.accelerationStructureReference=m.address;
     bool valid=true;
     for(int r=0;r<3;r++)for(int c=0;c<4;c++){
       float v=frame->pose[i][3*c+r];valid &= fabs(v)<(c==3?10000.f:1.01f);
       obj.transform.matrix[r][c]=v;
     }
     if(valid)active++;
     break;
   }
 }
 begin();recordScene(active);vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,pipeline);vkCmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,pl,0,1,&ds,0,nullptr);
 vkCmdPushConstants(cmd,pl,VK_SHADER_STAGE_COMPUTE_BIT,0,64,camera);vkCmdDispatch(cmd,48,27,1);submit();
 memcpy(frame->rgba,image.data,N*4);memcpy(frame->refl,(U*)image.data+N,N*4);memcpy(frame->uv,(U*)image.data+2*N,N*4);__atomic_store_n(&frame->done,req,__ATOMIC_RELEASE);
 if(req%600==1){
 U hits=count_if(frame->rgba,frame->rgba+N,[](U v){return v!=0;});
 printf("scene %.15s: %u instances, %zu vehicle pixels\n",frame->car,active,
    size_t(count_if(frame->refl,frame->refl+N,[](U v){return (v>>24)==255;})));
 printf("frame %u: %u hits, eye %.1f %.1f %.1f projection %.3f %.3f\n",req,hits,camera[12],camera[13],camera[14],camera[3],camera[7]);
 if(argc>1)return hits?0:6;
 }
 }
}
