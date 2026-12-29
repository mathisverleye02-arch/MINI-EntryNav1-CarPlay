/* Offline descriptor replay. Link only the matching code, no libusb calls. */
#include "../linux/cp_usb.h"
#include <assert.h>
#include <stdio.h>
#include <errno.h>
static unsigned get(unsigned limit){
    unsigned n;
    assert(scanf("%u",&n)==1 && n<=limit);
    return n;
}
int main(void){
    struct libusb_interface_descriptor alt[32]={0};
    struct libusb_interface interfaces[32]={0};
    struct libusb_endpoint_descriptor ep[32][16]={0};
    struct libusb_config_descriptor cfg={.interface=interfaces};
    cfg.bConfigurationValue=get(255);
    unsigned count=get(32);
    for(unsigned i=0;i<count;i++){
        struct libusb_interface_descriptor *a=&alt[i];
        a->bInterfaceNumber=get(254);
        a->bAlternateSetting=get(255);
        a->bInterfaceClass=get(255);
        a->bInterfaceSubClass=get(255);
        a->bInterfaceProtocol=get(255);
        a->bNumEndpoints=get(16);
        a->endpoint=ep[i];
        for(unsigned j=0;j<a->bNumEndpoints;j++){
            ep[i][j].bEndpointAddress=get(255);
            ep[i][j].bmAttributes=get(3);
            ep[i][j].wMaxPacketSize=get(65535);
        }
        if(!i || alt[i-1].bInterfaceNumber!=a->bInterfaceNumber)
            interfaces[cfg.bNumInterfaces++].altsetting=a;
        interfaces[cfg.bNumInterfaces-1].num_altsetting++;
    }
    struct usb u={0};
    assert(usb_layout(&u,&cfg,-1)==(cfg.bConfigurationValue>=5?ENOTUNIQ:ENOTSUP));
    for(int i=0;i<255;i++){
        if(usb_layout(&u,&cfg,i))continue;
        assert(u.ncm_ctrl==(unsigned)i && u.ncm_data==(unsigned)i+1 && u.ncm_alt==1);
        assert(u.mux_ifc==1 && u.mux_in.endpoint==133 && u.mux_out.endpoint==4);
        printf("%d %u %u %u\n",i,u.ncm_in.endpoint,u.ncm_out.endpoint,u.ncm_int.endpoint);
    }
    return 0;
}
