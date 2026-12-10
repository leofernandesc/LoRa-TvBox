#include "sdkconfig.h"
#if defined(CONFIG_LTV_BENCH_AUTH_V4)
#include "auth_rf_bench.h"
#include "bench_security_v4.h"
#include "driver/usb_serial_jtag.h"
#include "driver/usb_serial_jtag_vfs.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <string.h>

#define AUTH_WINDOW_US 60000000ull
#define AUTH_MAX_TX 40u
#if defined(CONFIG_LTV_BENCH_AUTH_AUTO_V4)
#define AUTH_AUTO 1u
#define AUTH_TARGET_SESSIONS 2u
static ltv_v4_peers_t peers;
static uint32_t observed_completed,first_duplicates;
#else
#define AUTH_AUTO 0u
#define AUTH_TARGET_SESSIONS 1u
#endif
static const char *TAG="ltv_auth_bench";
static ltv_v4_node_t node;
static ltv_bench_security_t security;
static ltv_radio_status_t (*raw_tx)(ltv_radio_hal_t *,const uint8_t *,uint8_t,uint32_t);
static bool armed,used,stopped,started;
static uint64_t deadline;
static unsigned attempts,tx_ok,denied;

static ltv_radio_status_t gated_tx(ltv_radio_hal_t *r,const uint8_t *p,uint8_t n,uint32_t timeout)
{
    uint64_t now=(uint64_t)esp_timer_get_time();
    uint8_t type=p && n>=2u?(p[1]&15u):0u;
    bool allowed=p && n>=2u && p[0]==LTV_DTN_MAGIC &&
        (p[1]>>4)==LTV_DTN_V4_VERSION && type>=LTV_PKT_HS_OFFER &&
        type<=LTV_V4_PKT_DATA_PIECE;
    const ltv_lora_modulation_t *m=&r->active_mod;
    if(!armed || !security.ready || !raw_tx || !allowed || attempts>=AUTH_MAX_TX ||
       now>=deadline || m->freq_hz!=915500000u || m->bw_khz!=500u ||
       m->sf!=8u || m->cr_denom!=5u || m->tx_power_dbm!=2 ||
       !m->explicit_header || !m->crc_enabled){
        denied++;return LTV_RADIO_ERR_UNSUPPORTED;
    }
    if(timeout>(deadline-now)/1000u){denied++;return LTV_RADIO_ERR_TIMEOUT;}
    attempts++;
    ltv_radio_status_t st=raw_tx(r,p,n,timeout);
    if(st==LTV_RADIO_OK)tx_ok++;
    ESP_LOGI(TAG,"AUTH_TX type=%u len=%u st=%d",type,n,(int)st);
    return st;
}
bool ltv_auth_bench_install_gate(ltv_radio_hal_t *r)
{
    if(!r || !r->transmit || raw_tx || r->transmit==gated_tx)return false;
    raw_tx=r->transmit;r->transmit=gated_tx;return true;
}
static size_t expected(uint16_t origin,uint32_t seq,uint8_t *p)
{
    static const size_t sizes[]={16,64,240};
    if(origin<1u || origin>2u || seq<1u || seq>3u)return 0;
    size_t n=sizes[seq-1u];
    for(size_t k=0;k<n;k++)p[k]=(uint8_t)(k^(origin*31u)^(seq*17u));
    p[0]='L';p[1]='T';p[2]='V';p[3]=0;p[4]=(uint8_t)origin;p[5]=(uint8_t)seq;
    return n;
}
static bool records(void)
{
    unsigned masks[2]={0};bool valid=true;uint8_t p[240];
    for(size_t k=0;k<LTV_STORE_MAX_ITEMS;k++){
        const ltv_store_item_t *it=&node.store->items[k];
        if(!it->valid)continue;
        size_t n=expected(it->origin_id,it->bundle_seq,p);
        bool ok=n && !it->delivered_to_gateway && !it->frag_idx &&
            it->frag_total==1u && it->priority==LTV_PRIO_TELEMETRY_RECENT &&
            n==it->payload_len && !memcmp(p,it->payload,n);
        if(ok){
            unsigned bit=1u<<(it->bundle_seq-1u);
            if(masks[it->origin_id-1u]&bit)ok=false;
            masks[it->origin_id-1u]|=bit;
        }
        ESP_LOGI(TAG,"AUTH_RECORD origin=%u seq=%lu len=%u exact=%u",
            it->origin_id,(unsigned long)it->bundle_seq,it->payload_len,(unsigned)ok);
        valid=valid && ok;
    }
    ESP_LOGI(TAG,"AUTH_MASKS local=0x%x peer=0x%x",
        masks[node.cfg.node_id-1u],masks[2u-node.cfg.node_id]);
    return valid && masks[0]==7u && masks[1]==7u &&
        ltv_store_count_active(node.store,NULL)==6u && !node.store->stats_gateway_purged;
}
static void status(void)
{
    ESP_LOGI(TAG,"AUTH_STATUS node=%u armed=%u used=%u state=%u attempts=%u tx_ok=%u denied=%u sessions=%lu physical_tx=%lu physical_rx=%lu sack_tx=%lu sack_rx=%lu retries=%lu timeouts=%lu errors=%lu security_errors=%lu cad_busy=%lu unique=%lu dup=%lu purge=%lu",
        node.cfg.node_id,(unsigned)armed,(unsigned)used,(unsigned)node.state,attempts,tx_ok,denied,
        (unsigned long)node.sessions,(unsigned long)node.physical_tx,(unsigned long)node.physical_rx,
        (unsigned long)node.sacks_tx,(unsigned long)node.sacks_rx,(unsigned long)node.handshake_retries,
        (unsigned long)node.timeouts,(unsigned long)node.radio_errors,(unsigned long)node.security_errors,
        (unsigned long)node.cad_busy,(unsigned long)node.store->stats_rx_unique,
        (unsigned long)node.store->stats_rx_duplicates,(unsigned long)node.store->stats_gateway_purged);
    ESP_LOGI(TAG,"AUTH_AUTO_STATUS auto=%u completed=%lu active_peer=%u charged_us=%llu credit_us=%llu airtime_denied=%lu",
        AUTH_AUTO,(unsigned long)node.completed_encounters,node.cfg.peer_id && node.peers?node.cfg.peer_id:0u,
        (unsigned long long)node.airtime_charged_us,(unsigned long long)node.airtime_credit_us,
        (unsigned long)node.airtime_denied);
    ESP_LOGI(TAG,"AUTH_RAM node_bytes=%u store_bytes=%u internal_free=%u internal_min=%u stack_hwm_bytes=%u",
        (unsigned)sizeof(node),(unsigned)sizeof(*node.store),
        (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT),
        (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT),
        (unsigned)uxTaskGetStackHighWaterMark(NULL));
}
static void finish(const char *reason)
{
    armed=false;stopped=true;
    bool clean=node.state==LTV_V4_NODE_IDLE;
    ltv_v4_node_abort(&node);
    ltv_bench_security_clear(&security);
    ltv_radio_status_t st=node.radio->standby(node.radio);
    bool exact=records();
    bool pass=clean && exact && node.sessions==AUTH_TARGET_SESSIONS && node.sacks_tx && node.sacks_rx &&
        node.physical_rx>=4u && !node.timeouts && !node.radio_errors &&
        !node.security_errors && !denied && attempts==tx_ok && st==LTV_RADIO_OK &&
        !strcmp(reason,"session_end");
#if defined(CONFIG_LTV_BENCH_AUTH_AUTO_V4)
    pass=pass && node.completed_encounters==AUTH_TARGET_SESSIONS &&
        observed_completed==AUTH_TARGET_SESSIONS && !peers.active_peer &&
        !node.cfg.peer_id && !node.airtime_denied &&
        node.airtime_charged_us>0u && node.store->stats_rx_unique==3u &&
        node.store->stats_rx_duplicates==first_duplicates;
#endif
    status();
    ESP_LOGI(TAG,"AUTH_RESULT %s reason=%s standby=%d RF_LOCKED=1",pass?"PASS":"FAIL",reason,(int)st);
}
static void command(const char *cmd)
{
    if(!strcmp(cmd,"STATUS")){status();return;}
    if(!strcmp(cmd,"ABORT")){if(armed)finish("abort");return;}
#if defined(CONFIG_LTV_BENCH_AUTH_AUTO_V4)
    bool arm=!strcmp(cmd,"ARM_AUTO"),start=false;
    if(!arm || used || stopped || !security.ready){
#else
    bool arm=!strcmp(cmd,"ARM"),start=!strcmp(cmd,"START");
    if((!arm && !start) || used || stopped || !security.ready ||
       (arm && node.cfg.node_id!=1u) || (start && node.cfg.node_id!=2u)){
#endif
        ESP_LOGW(TAG,"AUTH_COMMAND_REJECTED");return;
    }
    used=true;
    if(node.radio->standby(node.radio)!=LTV_RADIO_OK ||
       node.radio->start_rx_continuous(node.radio)!=LTV_RADIO_OK){finish("rx_start_failed");return;}
    uint64_t now=(uint64_t)esp_timer_get_time();
    deadline=now+AUTH_WINDOW_US;armed=true;
#if defined(CONFIG_LTV_BENCH_AUTH_AUTO_V4)
    /* Preserve the randomized startup delay relative to authorization,
       not boot. No FSM tick has run yet. */
    node.auto_next=now+(node.auto_next-node.auto_now);
#endif
    if(start && !ltv_v4_node_start(&node,(uint64_t)esp_timer_get_time())){
        finish("start_failed");return;
    }
    started=start;
    ESP_LOGI(TAG,"AUTH_%s node=%u window_ms=60000",start?"STARTED":"ARMED",node.cfg.node_id);
}
void ltv_auth_bench_run(ltv_radio_hal_t *r,ltv_bundle_store_t *store,
                        uint16_t id,const ltv_lora_modulation_t *profile)
{
    if(!r || !store || !profile || r->transmit!=gated_tx || !raw_tx ||
       id<1u || id>2u || profile->freq_hz!=915500000u || profile->bw_khz!=500u ||
       profile->sf!=8u || profile->cr_denom!=5u || profile->tx_power_dbm!=2){
        ESP_LOGE(TAG,"AUTH_LOCKED reason=profile");return;
    }
    /* Isolated bench: no Wi-Fi/BT/ADC clients or TV Box bridge. */
    esp_err_t err=ltv_bench_security_load(&security,id,(uint16_t)(3u-id),true);
    if(err!=ESP_OK){ESP_LOGE(TAG,"AUTH_LOCKED reason=credentials err=%s",esp_err_to_name(err));return;}
    ltv_v4_node_cfg_t cfg={.node_id=id,.peer_id=(uint16_t)(3u-id),.role=LTV_ROLE_BOAT_MOBILE,
        .max_slots=2,.fixed_mod=*profile,.key=ltv_bench_security_key,
        .entropy=ltv_bench_security_entropy,.security_ctx=&security};
#if defined(CONFIG_LTV_BENCH_AUTH_AUTO_V4)
    uint16_t other=cfg.peer_id;cfg.peer_id=0;
    bool initialized=ltv_v4_node_init_auto(&node,&cfg,r,store,&peers,&other,1,
                                           (uint64_t)esp_timer_get_time());
#else
    bool initialized=ltv_v4_node_init(&node,&cfg,r,store);
#endif
    if(!initialized || r->standby(r)!=LTV_RADIO_OK){
        ltv_bench_security_clear(&security);ESP_LOGE(TAG,"AUTH_LOCKED reason=radio");return;
    }
    uint8_t p[240];
    for(uint32_t seq=1;seq<=3;seq++){
        uint32_t actual=0;size_t n=expected(id,seq,p);
        if(!ltv_store_enqueue_bundle(store,LTV_PRIO_TELEMETRY_RECENT,0,p,n,&actual) || actual!=seq){
            ltv_bench_security_clear(&security);ESP_LOGE(TAG,"AUTH_LOCKED reason=seed");return;
        }
    }
    usb_serial_jtag_driver_config_t usb={.rx_buffer_size=256,.tx_buffer_size=2048};
    err=usb_serial_jtag_driver_install(&usb);
    if(err!=ESP_OK){ltv_bench_security_clear(&security);ESP_LOGE(TAG,"AUTH_LOCKED reason=usb");return;}
    usb_serial_jtag_vfs_use_driver();
    ESP_LOGI(TAG,"AUTH_READY node=%u peer=%u seed=3 RF_LOCKED=1 TX_MAX=%u freq=915500000 bw=500 sf=8 chip_dbm=2 auto=%u target=%u",
        id,3u-id,AUTH_MAX_TX,AUTH_AUTO,AUTH_TARGET_SESSIONS);
    status();
    char line[32];size_t pos=0;bool discard=false;
    for(;;){
        uint8_t buf[32];int nr=usb_serial_jtag_read_bytes(buf,sizeof(buf),0);
        for(int k=0;k<nr;k++){
            uint8_t c=buf[k];
            if(c=='\n' || c=='\r'){
                if(pos && !discard){line[pos]=0;command(line);}
                pos=0;discard=false;
            }else if(!discard){
                if(pos>=sizeof(line)-1u || c<32u || c>126u){pos=0;discard=true;}
                else line[pos++]=(char)c;
            }
        }
        if(armed){
            uint64_t now=(uint64_t)esp_timer_get_time();
            if(now>=deadline || attempts>=AUTH_MAX_TX)finish("limit");
            else{
                ltv_v4_node_tick(&node,now);
                if(node.state!=LTV_V4_NODE_IDLE)started=true;
                if(node.timeouts || node.radio_errors || node.security_errors || denied ||
                   !security.ready || node.state==LTV_V4_NODE_FAULT)finish("session_error");
#if defined(CONFIG_LTV_BENCH_AUTH_AUTO_V4)
                else if(node.airtime_denied)finish("airtime");
                else if(node.state==LTV_V4_NODE_IDLE &&
                        node.completed_encounters>observed_completed){
                    observed_completed=node.completed_encounters;
                    bool exact=records();
                    ESP_LOGI(TAG,"AUTH_PROGRESS completed=%lu unique=%lu dup=%lu exact=%u charged_us=%llu",
                        (unsigned long)observed_completed,(unsigned long)store->stats_rx_unique,
                        (unsigned long)store->stats_rx_duplicates,(unsigned)exact,
                        (unsigned long long)node.airtime_charged_us);
                    if(!exact || store->stats_rx_unique!=3u)finish("record_mismatch");
                    else if(observed_completed==1u)first_duplicates=store->stats_rx_duplicates;
                    else finish("session_end");
                }
#else
                else if(started && node.state==LTV_V4_NODE_IDLE)finish("session_end");
#endif
            }
        }
        vTaskDelay(pdMS_TO_TICKS(5));
    }
}
#else
typedef int ltv_auth_bench_disabled_translation_unit_t;
#endif
