#include "bench_security_v4.h"
#include "bootloader_random.h"
#include "esp_random.h"
#include "nvs.h"
#include "nvs_flash.h"
#include <string.h>

static void wipe(void *p,size_t n)
{ volatile uint8_t *v=p;while(n--) *v++=0; }
static bool nonzero(const uint8_t *p,size_t n)
{uint8_t v=0;for(size_t i=0;i<n;i++)v|=p[i];return v!=0;}

void ltv_bench_security_clear(ltv_bench_security_t *s)
{if(s)wipe(s,sizeof(*s));}

esp_err_t ltv_bench_security_load(ltv_bench_security_t *s,uint16_t local_id,
                                 uint16_t peer_id,bool exclusive_entropy)
{
    if(!s)return ESP_ERR_INVALID_ARG;
    ltv_bench_security_clear(s);
    if(!local_id || !peer_id || local_id==peer_id || !exclusive_entropy)
        return ESP_ERR_INVALID_ARG;
    esp_err_t err=nvs_flash_init_partition(LTV_BENCH_KEY_PARTITION);
    if(err!=ESP_OK)return err;
    nvs_handle_t h;
    err=nvs_open_from_partition(LTV_BENCH_KEY_PARTITION,LTV_BENCH_KEY_NAMESPACE,NVS_READONLY,&h);
    if(err!=ESP_OK)return err;
    uint8_t schema=0;uint16_t local=0,peer=0;size_t len=sizeof(s->root);
    err=nvs_get_u8(h,"schema",&schema);
    if(err==ESP_OK)err=nvs_get_u16(h,"local_id",&local);
    if(err==ESP_OK)err=nvs_get_u16(h,"peer_id",&peer);
    if(err==ESP_OK && (schema!=1u || local!=local_id || peer!=peer_id))err=ESP_ERR_INVALID_STATE;
    if(err==ESP_OK)err=nvs_get_blob(h,"root",s->root,&len);
    nvs_close(h);
    if(err==ESP_OK && (len!=sizeof(s->root) || !nonzero(s->root,len)))err=ESP_ERR_INVALID_STATE;
    if(err!=ESP_OK){ltv_bench_security_clear(s);return err;}
    s->local_id=local;s->peer_id=peer;s->ready=true;
    return ESP_OK;
}

bool ltv_bench_security_key(void *ctx,uint16_t peer,uint8_t key[32])
{
    ltv_bench_security_t *s=ctx;
    if(!key)return false;
    if(!s || !s->ready || peer!=s->peer_id){wipe(key,32);return false;}
    memcpy(key,s->root,32);return true;
}

bool ltv_bench_security_entropy(void *ctx,uint8_t *out,size_t len)
{
    ltv_bench_security_t *s=ctx;
    if(!out || len!=16u)return false;
    if(!s || !s->ready){wipe(out,len);return false;}
    /* ESP-IDF v5.5: RF off; enable internal SAR noise source only while
       sampling. No ADC/RF client may run concurrently in this bench image. */
    bootloader_random_enable();
    esp_fill_random(out,len);
    bootloader_random_disable();
    if(!nonzero(out,len) || (s->nonce_seen && !memcmp(out,s->last_nonce,len))){
        wipe(out,len);ltv_bench_security_clear(s);return false;
    }
    memcpy(s->last_nonce,out,len);s->nonce_seen=true;return true;
}
