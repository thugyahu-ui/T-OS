#ifndef TOS_CONTAINER_H
#define TOS_CONTAINER_H

#include <stddef.h>
#include <sys/types.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    char arch[32];            
    int  is_termux;           
    int  is_bionic;           
    char glibc_loader[256];   
    int  has_proot;           
    char proot_rootfs[256];   
    int  userns_supported;    
    int  sandbox_tier;        
    int  landlock_abi;        
} TosHostInfo;

typedef struct {
    const char* app_id;         
    const char* app_dir;        
    const char* exec_rel;       
    const char* tos_space_dir;  
    const char* appdata_dir;    
    int is_deb_overlay;         
    int enable_seccomp;         
    int enable_network;         
    int ipc_memfd;              
    int enable_landlock;        
} TosContainerConfig;

void tos_probe_host(TosHostInfo* out);

pid_t tos_container_launch(const TosContainerConfig* cfg, char* err_buf, size_t err_cap);

int tos_container_userns_supported(void);

int tos_container_landlock_abi(void);

void tos_ensure_virtual_os_files(const char* tos_space_dir);

#ifdef __cplusplus
}
#endif

#endif 
