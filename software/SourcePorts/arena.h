#pragma once
#include <cstddef>
#include <cstdlib>
#include <new>
#ifndef PORT_POOL_BYTES
#define PORT_POOL_BYTES (8*1024*1024)
#endif
#ifndef PORT_MEMORY
#ifdef PORT_FIRMWARE
#define PORT_MEMORY __attribute__((section(".sdram_bss")))
#else
#define PORT_MEMORY
#endif
#endif
alignas(16) static PORT_MEMORY unsigned char portPool[PORT_POOL_BYTES];
static size_t poolUsed=0;
void* custom_pool_allocate(size_t n){n=(n+15)&~size_t(15);if(n>PORT_POOL_BYTES-poolUsed)std::abort();auto p=portPool+poolUsed;poolUsed+=n;return p;}
#ifdef PORT_FIRMWARE
// Reusable SDRAM heap: upstream CloudSeed allocates temporary random-seed vectors
// when controls change. A bump allocator would eventually exhaust memory.
namespace portheap {
struct alignas(16) Block {size_t size;Block* next;bool free;};
alignas(16) static PORT_MEMORY unsigned char data[8*1024*1024];
static Block* first=nullptr;static size_t live=0,peak=0;
void* alloc(size_t n){n=(n+15)&~size_t(15);if(!n)n=16;if(!first){first=reinterpret_cast<Block*>(data);*first={sizeof(data)-sizeof(Block),nullptr,true};}for(Block* b=first;b;b=b->next)if(b->free&&b->size>=n){if(b->size>n+sizeof(Block)+16){auto tail=reinterpret_cast<Block*>(reinterpret_cast<unsigned char*>(b+1)+n);*tail={b->size-n-sizeof(Block),b->next,true};b->next=tail;b->size=n;}b->free=false;live+=b->size;peak=live>peak?live:peak;return b+1;}std::abort();}
void release(void* p){if(!p)return;auto b=static_cast<Block*>(p)-1;live-=b->size;b->free=true;for(auto i=first;i&&i->next;){if(i->free&&i->next->free){i->size+=sizeof(Block)+i->next->size;i->next=i->next->next;}else i=i->next;}}
}
void* operator new(size_t n){return portheap::alloc(n);}void* operator new[](size_t n){return portheap::alloc(n);}
void operator delete(void* p) noexcept{portheap::release(p);}void operator delete[](void* p) noexcept{portheap::release(p);}void operator delete(void* p,size_t) noexcept{portheap::release(p);}void operator delete[](void* p,size_t) noexcept{portheap::release(p);}
#endif
