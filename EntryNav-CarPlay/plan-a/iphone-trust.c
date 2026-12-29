/* Local, interactive iPhone trust and CarKit probe. No user-data services. */
#define _POSIX_C_SOURCE 200809L
#include <libimobiledevice/libimobiledevice.h>
#include <libimobiledevice/lockdown.h>
#include <libimobiledevice/service.h>
#include <stdio.h>
#ifdef MINI_MAC
#include <signal.h>
static int sample_gate(const char *event){
    puts(event);
    return getchar()=='+'?0:1;
}
#endif
#include "iap2-link.h"
#include "mini-identify.h"
#ifdef ARM_BRIDGE
#include "iphone-bridge.h"
#else
static int send_link(void *ctx,const unsigned char *p,unsigned n){
    uint32_t sent=0;
    return service_send(ctx,(const char*)p,n,&sent)==SERVICE_E_SUCCESS && sent==n?0:-1;
}
static int read_link(void *ctx,unsigned char *p,unsigned n,unsigned ms){
    uint32_t got=0;
    service_error_t rc=service_receive_with_timeout(ctx,(char*)p,n,&got,ms);
    if(rc==SERVICE_E_TIMEOUT)return 0;
    return rc==SERVICE_E_SUCCESS && got?(int)got:-1;
}
#endif
#ifdef ARM_BRIDGE
int main(int argc,char **argv){
    if(argc!=2)return 2;
    image=argv[1];
#else
int main(void){
#endif
    setbuf(stdout,NULL);
    idevice_t phone=NULL;
    lockdownd_client_t client=NULL;
    lockdownd_service_descriptor_t desc=NULL;
    service_client_t stream=NULL;
    int result=1;
#ifdef MINI_MAC
    signal(SIGPIPE,SIG_IGN);
    char target[96];
    if(!fgets(target,sizeof target,stdin) || !strchr(target,'\n'))return 2;
    target[strcspn(target,"\n")]=0;
    if(!*target || idevice_new_with_options(&phone,target,IDEVICE_LOOKUP_USBMUX)!=IDEVICE_E_SUCCESS){
        puts("Geselecteerde USB-iPhone niet bereikbaar");return 1;
    }
#else
    for(int i=0;i<10 && !phone;i++){
        if(idevice_new(&phone,NULL)==IDEVICE_E_SUCCESS)break;
        sleep(1);
    }
#endif
    if(!phone){puts("Geen iPhone in lokale USB-dienst");return 1;}
    for(int i=0;i<45;i++){
        lockdownd_error_t rc=lockdownd_client_new_with_handshake(phone,&client,"MINI-USB-test");
        if(rc==LOCKDOWN_E_SUCCESS)break;
        if(client){lockdownd_client_free(client);client=NULL;}
        if(rc!=LOCKDOWN_E_PAIRING_DIALOG_RESPONSE_PENDING){
            printf("Lockdown %d %s\n",rc,lockdownd_strerror(rc));goto out;
        }
        if(!i)puts("Wacht op Vertrouw op iPhone");
        sleep(2);
    }
    if(!client){puts("Geen toestemming ontvangen");goto out;}
    puts("Vertrouwde Lockdown-sessie actief");
    lockdownd_error_t rc=lockdownd_start_service(client,"com.apple.carkit.service",&desc);
    if(rc!=LOCKDOWN_E_SUCCESS || !desc){
        printf("CarKit %d %s\n",rc,lockdownd_strerror(rc));goto out;
    }
    printf("CarKit gestart, SSL=%d\n",desc->ssl_enabled);
#ifdef MINI_MAC
    if(!desc->ssl_enabled){puts("Geen SSL aangeboden. Proef gestopt.");goto out;}
#endif
    if(service_client_new(phone,desc,&stream)!=SERVICE_E_SUCCESS || !stream){
        puts("CarKit-datakanaal niet geopend");goto out;
    }
#ifdef ARM_BRIDGE
    result=arm_bridge(stream);
#else
#ifdef MINI_MAC
    if(sample_gate("MAC_OPEN"))goto out;
#endif
    struct iap2_io io={send_link,read_link,stream};
    struct iap_link link;
    int64_t begin=mini_clock_ms();
    int status=iap_open_link(&io,41,5000,&link);
    int64_t linked=mini_clock_ms();
    printf("iAP2 verbinding duur_ms=%lld code=%d\n",(long long)(linked-begin),status);
    if(status){printf("iAP2 gestopt: %s\n",strerror(status));goto out;}
    printf("iAP2 link bevestigd, controlekanaal %u, maximum %u\n",link.control,link.limit);
    struct mini_phone_probe report;
    status=mini_identify_report(&io,&link,&report);
    printf("Identificatie duur_ms=%lld profiel=%d certificaatvraag=%d code=%d\n",
           (long long)(mini_clock_ms()-linked),report.accepted,report.requested,status);
    if(status){printf("Identificatie gestopt: %s\n",strerror(status));goto out;}
    if(!report.requested || !report.accepted)goto out;
    printf("AA00 na %lld ms vanaf profielacceptatie. Geen certificaat verzonden.\n",(long long)report.delay);
#ifdef MINI_MAC
    if(sample_gate("MAC_AA00"))goto out;
#endif
    puts("Gestopt voor authenticatie. Geen fysieke MFi-provider.");
    result=0;
#endif
out:
    if(stream)service_client_free(stream);
    if(desc)lockdownd_service_descriptor_free(desc);
    if(client)lockdownd_client_free(client);
    idevice_free(phone);
    return result;
}
