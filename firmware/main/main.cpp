// Local AtomS3R trial: StackChan 6-layer chibi-ASR + Koyori Nano, no network.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cstdint>
#include <string>
#include <vector>
#include <M5Unified.h>
#include "KoyoriVoice.h"
extern "C" {
#include "klm.h"
#include "miniz.h"
}
#include "lm_model.h"
#include "face_ui.hpp"
#include "efont_kana.h"
#include "button_gesture.hpp"
#include "recent_dialogue.hpp"
#include "semantic_memory.hpp"
#include "nvs_flash.h"
#include "nvs.h"
#include "esp_partition.h"
#include "esp_attr.h"
#include "esp_heap_caps.h"
#include "esp_rom_crc.h"
#include "esp_timer.h"
#include "driver/usb_serial_jtag.h"
#include "driver/usb_serial_jtag_vfs.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "ralomi_bridge.h"
#include "asr6_preview.h"
#include "asr_input.hpp"
#include "utterance.hpp"
#include "asr_edges.hpp"
void asr6_threads(int);
namespace {
constexpr int rate=16000, block=4*Utterance::samples, cap=(Utterance::waitFrames+Utterance::maxVoiceFrames+12)*Utterance::samples;
static int64_t turnEnd=0, firstQueue=0;
#ifdef ATOM_HANDSFREE_QUIET_BOOT
static bool quietOutput=true;
#else
static bool quietOutput=false;
#endif
static RecentDialogue memory;
static SemanticMemory semantic;
static nvs_handle_t semanticNvs=0;
static bool semanticReady=false;
static int64_t proactiveDue=0,lastProactive=0;
static void semanticInit(){
    esp_err_t err=nvs_flash_init(); // Never erase the factory/settings partition.
    nvs_stats_t stats{};
    if(err==ESP_OK)err=nvs_get_stats(nullptr,&stats);
    if(err==ESP_OK)err=nvs_open("localmind",NVS_READWRITE,&semanticNvs);
    if(err==ESP_OK){
        SemanticMemory::Data d{};size_t n=sizeof(d);
        err=nvs_get_blob(semanticNvs,"v1",&d,&n);
        if(err==ESP_ERR_NVS_NOT_FOUND){semanticReady=true;err=ESP_OK;}
        else if(err==ESP_OK&&n==sizeof(d)&&semantic.load(d))semanticReady=true;
        // A corrupted/version-mismatched record is not overwritten silently.
    }
    printf("SEM_INIT persistent=%d err=%d free_entries=%u record=%u\n",semanticReady,(int)err,(unsigned)stats.free_entries,(unsigned)sizeof(semantic.data));fflush(stdout);
}
static bool semanticSave(){
    if(!semanticReady)return false;
    esp_err_t err=nvs_set_blob(semanticNvs,"v1",&semantic.data,sizeof(semantic.data));
    if(err==ESP_OK)err=nvs_commit(semanticNvs);
    printf("SEM_SAVE ok=%d err=%d\n",err==ESP_OK,(int)err);fflush(stdout);return err==ESP_OK;
}
static void semanticStatus(){
    printf("SEM_STATUS persistent=%d name=%s evidence=%u\n",semanticReady,semantic.data.name,(unsigned)semantic.data.nameEvidence);
    for(const auto&t:semantic.data.topics)if(t.text[0])printf("SEM_TOPIC text=%s weight=%d evidence=%u offered=%u\n",t.text,(int)t.weight,(unsigned)t.evidence,(unsigned)t.offered);
    printf("SEM_DONE\n");fflush(stdout);
}
static const lgfx::U8g2font kanaFont(efont_kana_12);
// The face task acknowledges that its LCD transfer is finished before this
// full-screen guide draws. Show it while models load, without starting the mic.
static int64_t drawStartupGuide() {
    face::setVisible(false);
    M5.Display.startWrite();
    M5.Display.fillScreen(TFT_BLACK);
    M5.Display.setFont(&kanaFont); M5.Display.setTextSize(1);
    M5.Display.setTextColor(TFT_CYAN); M5.Display.setCursor(4,8); M5.Display.print("操作方法");
    M5.Display.drawFastHLine(4,23,120,TFT_DARKGREY);
    M5.Display.setTextColor(TFT_GREEN); M5.Display.setCursor(4,31); M5.Display.print("短押し");
    M5.Display.setTextColor(TFT_WHITE); M5.Display.setCursor(4,46); M5.Display.print("会話開始／停止");
    M5.Display.drawFastHLine(4,65,120,TFT_DARKGREY);
    M5.Display.setTextColor(TFT_GREEN); M5.Display.setCursor(4,74); M5.Display.print("長押し（0.8秒）");
    M5.Display.setTextColor(TFT_WHITE); M5.Display.setCursor(4,90); M5.Display.print("顔／文字 切替");
    M5.Display.setTextColor(TFT_LIGHTGREY); M5.Display.setCursor(4,111); M5.Display.print("まもなく かおへ");
    M5.Display.endWrite(); M5.Display.display(); M5.Display.waitDMA(); M5.Display.waitDisplay();
    auto now=esp_timer_get_time();
    printf("STARTUP_GUIDE shown t_ms=%lld\n",(long long)(now/1000));fflush(stdout);
    return now;
}
static std::string heardText,replyText,pendingReply,uiStatus,uiHint;
static bool textMode=false;
static micui::Control micControl;
static micui::Phase uiMic=micui::Phase::Off;
static uint16_t micColor(){
    switch(uiMic){case micui::Phase::Ready:return TFT_GREEN;case micui::Phase::Preparing:return TFT_YELLOW;case micui::Phase::Capturing:return TFT_CYAN;default:return TFT_LIGHTGREY;}
}
static const char* micLabel(){
    switch(uiMic){case micui::Phase::Ready:return "MIC READY - SPEAK";case micui::Phase::Preparing:return "MIC PREPARING";case micui::Phase::Capturing:return "MIC LISTENING";default:return "MIC OFF - PRESS";}
}
static unsigned uiPage=0;
static int64_t uiChanged=0;
static constexpr int charsPerLine=10,linesPerPanel=3;
static std::vector<std::string> wrapText(const std::string &text) {
    std::vector<std::string> lines;
    std::string line;int chars=0;
    for(size_t at=0;at<text.size();) {
        const unsigned char c=text[at];
        size_t len=c<0x80?1:c<0xe0?2:c<0xf0?3:4;
        if(at+len>text.size())break;
        if(c=='\n'||chars==charsPerLine) {lines.push_back(line);line.clear();chars=0;if(c=='\n'){++at;continue;}}
        line.append(text,at,len);at+=len;++chars;
    }
    if(!line.empty())lines.push_back(line);
    return lines;
}
static unsigned pagesFor(const std::vector<std::string>& lines) {return std::max(1u,unsigned((lines.size()+linesPerPanel-1)/linesPerPanel));}
static void drawPanel(const char *name,const std::vector<std::string>& lines,int y,uint16_t color) {
    const unsigned pages=pagesFor(lines),page=uiPage%pages;
    M5.Display.setFont(&fonts::Font0);M5.Display.setTextSize(1);
    M5.Display.setTextColor(color);M5.Display.setCursor(4,y);M5.Display.print(name);
    if(pages>1) {M5.Display.setCursor(96,y);M5.Display.printf("%u/%u",page+1,pages);}
    M5.Display.setFont(&kanaFont); M5.Display.setTextSize(1);
    M5.Display.setTextColor(TFT_WHITE);
    if(lines.empty()){M5.Display.setCursor(4,y+12);M5.Display.print("-");return;}
    for(unsigned l=0;l<linesPerPanel;++l) {
        unsigned k=page*linesPerPanel+l;
        if(k>=lines.size())break;
        M5.Display.setCursor(4,y+11+12*l);
        M5.Display.print(lines[k].c_str());
    }
}
static void drawTranscript() {
    auto heard=wrapText(heardText),reply=wrapText(replyText);
    M5.Display.startWrite();
    M5.Display.fillScreen(TFT_BLACK);
    M5.Display.setFont(&fonts::Font0);M5.Display.setTextSize(1);
    M5.Display.setTextColor(TFT_CYAN);M5.Display.setCursor(4,2);M5.Display.print(uiStatus.c_str());
    M5.Display.drawFastHLine(0,12,128,TFT_DARKGREY);
    drawPanel("YOU",heard,15,TFT_GREEN);
    M5.Display.drawFastHLine(0,63,128,TFT_DARKGREY);
    drawPanel("AI",reply,66,TFT_CYAN);
    M5.Display.setFont(&fonts::Font0); M5.Display.setTextSize(1);
    M5.Display.setTextColor(micColor());M5.Display.setCursor(4,119);M5.Display.print(micLabel());
    M5.Display.endWrite();
    // Commit the LCD transfer before the next inference/playback stage.
    M5.Display.display(); M5.Display.waitDMA(); M5.Display.waitDisplay();
    uiChanged=esp_timer_get_time();
    printf("TEXT_MIC mode=%s t_ms=%lld\n",micui::name(uiMic),(long long)(uiChanged/1000));fflush(stdout);
}
static void syncMic(){
    const auto next=micControl.phase();
    if(next==uiMic)return;
    const bool wasCapturing=uiMic==micui::Phase::Capturing;
    uiMic=next;face::setMic(next);
    if(wasCapturing){face::set(face::State::Idle);if(textMode&&uiStatus=="Listening...")uiStatus="Offline AI Talk";}
    if(textMode)drawTranscript();
    printf("MIC_UI mode=%s enabled=%d\n",micui::name(next),micControl.enabled());fflush(stdout);
}
static void setHandsFree(bool on){micControl.enable(on);syncMic();}
void showText(const char *status,const std::string &hint) {
    uiStatus=status;uiHint=hint;
    if(!std::all_of(uiHint.begin(),uiHint.end(),[](unsigned char c){return c<128;}))uiHint="";
    if(uiHint.size()>20)uiHint.resize(20);
    uiPage=0;drawTranscript();
}
static void tickTranscript() {
    if(esp_timer_get_time()-uiChanged<2500000)return;
    unsigned pages=std::max(pagesFor(wrapText(heardText)),pagesFor(wrapText(replyText)));
    if(pages>1) {++uiPage;drawTranscript();}
    else uiChanged=esp_timer_get_time();
}
void show(const char *status,const std::string& hint) {
    if(textMode){showText(status,hint);return;}
    using face::State;
    if(!strcmp(status,"Listening...")) face::set(State::Listening);
    else if(!strcmp(status,"Wait...")||!strcmp(status,"Recognizing...")||!strcmp(status,"Starting...")||!strcmp(status,"Thinking...")) face::set(State::Thinking);
    else if(!strcmp(status,"MIC ERROR")||!strcmp(status,"Try again")||!strcmp(status,"Playback error")) face::set(State::Error);
    else face::set(State::Idle);
}
static EXT_RAM_BSS_ATTR int16_t speak_buffers[3][1024];
static unsigned speak_slot=0, speak_used=0;
static bool replyAtFirstQueue=false;
static void displayHeard(const std::string &text,bool thinking) {
    heardText=text;replyText.clear();pendingReply.clear();
    if(!textMode){face::set(thinking?face::State::Thinking:face::State::Idle);return;}
    show("Recognized",thinking?"Thinking...":"Press to talk");
    printf("DISPLAY_HEARD t_ms=%lld heard_pages=%u reply_pages=0\n",
      (long long)(esp_timer_get_time()/1000),pagesFor(wrapText(heardText)));fflush(stdout);
}
static void displayReply(bool speaking) {
    replyText=pendingReply;
    if(!textMode)return;
    show(speaking?"Speaking...":"AI reply","");
    printf("DISPLAY_REPLY t_ms=%lld heard_pages=%u reply_pages=%u\n",
      (long long)(esp_timer_get_time()/1000),pagesFor(wrapText(heardText)),pagesFor(wrapText(replyText)));fflush(stdout);
}
static bool speak_flush() {
    if(!speak_used) return true;
    int64_t deadline=esp_timer_get_time()+2000000;
    while(M5.Speaker.isPlaying(0)>=2) { if(esp_timer_get_time()>deadline) return false; vTaskDelay(1); }
    // The mouth will only open once the TX DMA reports spoken PCM.
    if(!firstQueue){if(replyAtFirstQueue)displayReply(true);face::beginSpeech();}
    if(!M5.Speaker.playRaw(speak_buffers[speak_slot],speak_used,24000,false,1,0)) return false;
    if(!firstQueue) {
        firstQueue=esp_timer_get_time();
        printf("TTS_FIRST_QUEUE t_ms=%lld\n",(long long)(firstQueue/1000));fflush(stdout);
    }
    speak_slot=(speak_slot+1)%3; speak_used=0; return true;
}
static bool speak_sink(const int16_t* p,int n) {
    for(int i=0;i<n;++i) { speak_buffers[speak_slot][speak_used++]=p[i]; if(speak_used==1024 && !speak_flush()) return false; }
    return true;
}
static bool unmuteCodec() {
    m5gfx::i2c::i2c_temporary_switcher_t sw(1,GPIO_NUM_38,GPIO_NUM_39);
    auto &bus=M5.In_I2C; bool ok=bus.scanID(0x18);
    if(ok) { uint8_t v=bus.readRegister8(0x18,0x31,100000); ok=bus.writeRegister8(0x18,0x31,v&~0x60,100000); ok=ok && !(bus.readRegister8(0x18,0x31,100000)&0x60); }
    sw.restore(); return ok;
}

static bool configureMicCodec() {
    m5gfx::i2c::i2c_temporary_switcher_t sw(1,GPIO_NUM_38,GPIO_NUM_39);
    auto &bus=M5.In_I2C; bool ok=bus.scanID(0x18);
    if(ok) {
      printf("MIC_REG_BEFORE 00=%02x 01=%02x 02=%02x 0a=%02x 0d=%02x 0e=%02x 14=%02x 15=%02x 16=%02x 17=%02x\n",bus.readRegister8(0x18,0,100000),bus.readRegister8(0x18,1,100000),bus.readRegister8(0x18,2,100000),bus.readRegister8(0x18,0x0a,100000),bus.readRegister8(0x18,0x0d,100000),bus.readRegister8(0x18,0x0e,100000),bus.readRegister8(0x18,0x14,100000),bus.readRegister8(0x18,0x15,100000),bus.readRegister8(0x18,0x16,100000),bus.readRegister8(0x18,0x17,100000));
      // ES8311 I2S slave output 16 bits, analog MIC selected and PGA gain raised.
      ok=bus.writeRegister8(0x18,0x0a,0x0c,100000) && bus.writeRegister8(0x18,0x14,0x1a,100000) && bus.writeRegister8(0x18,0x17,0xef,100000);
      printf("MIC_REG_AFTER 0a=%02x 14=%02x 17=%02x ok=%d\n",bus.readRegister8(0x18,0x0a,100000),bus.readRegister8(0x18,0x14,100000),bus.readRegister8(0x18,0x17,100000),ok);
    }
    sw.restore(); return ok;
}

static bool echoSpeech(const std::string &text,bool reveal=false,uint8_t volume=120) {
    replyAtFirstQueue=reveal;
    if(text.empty()) return false;
    if(quietOutput){if(reveal)displayReply(false);printf("TTS MUTED\n");fflush(stdout);return true;}
    face::prepareAudio();
    M5.Mic.end(); if(!M5.Speaker.begin()) return false;
    M5.Speaker.setVolume(volume); if(!unmuteCodec()) { M5.Speaker.end(); return false; }
    static koyori::Voice voice; bool ok=true; speak_slot=0; speak_used=0;
    const int64_t start=esp_timer_get_time(); firstQueue=0;
    for(size_t pos=0;pos<text.size() && ok;) {
        size_t end=pos; int chars=0;
        while(end<text.size() && chars<16) { unsigned char c=text[end]; size_t len=c<0x80?1:c<0xe0?2:c<0xf0?3:4; if(end+len>text.size()) {ok=false;break;} end+=len; ++chars; }
        if(!ok || end<=pos) {ok=false;break;}
        std::string piece=text.substr(pos,end-pos); pos=end;
        // CTC can emit a standalone long-vowel marker at the beginning. Keep
        // the recognized text unchanged onscreen, but avoid invalid TTS input.
        while (piece.rfind("ー",0)==0) piece.erase(0,3);
        if(piece.empty()) continue;
        bool prepared=voice.prepare(piece);
        if(!prepared && voice.error().find("long mark")!=std::string::npos) {
            for(size_t at=piece.find("ー");at!=std::string::npos;at=piece.find("ー",at)) piece.erase(at,3);
            prepared=!piece.empty() && voice.prepare(piece);
        }
        if(!prepared || !voice.play(speak_sink)) {printf("TTS_ERROR %s\n",voice.error().c_str()); ok=false;}
    }
    if(ok) ok=speak_flush();
    int64_t deadline=esp_timer_get_time()+2000000;
    while(ok && M5.Speaker.isPlaying(0)) { if(esp_timer_get_time()>deadline) {ok=false;break;} vTaskDelay(1); }
    // isPlaying() refers to consumed source buffers, not the final I2S
    // DMA frames. Let the existing hardware queue finish before stopping.
    if(ok && firstQueue && face::observePlayback()) {
        const auto c=M5.Speaker.config();
        const size_t ms=(c.dma_buf_count*c.dma_buf_len*1000+c.sample_rate-1)/c.sample_rate;
        vTaskDelay(pdMS_TO_TICKS(std::min<size_t>(ms+8,150)));
    }
    M5.Speaker.stop(0); M5.Speaker.end();face::finishSpeech(ok); printf("TTS %s elapsed_ms=%lld first_queue_ms=%lld endpoint_to_queue_ms=%lld\n",ok?"DONE":"ERROR",(long long)((esp_timer_get_time()-start)/1000),firstQueue?(long long)((firstQueue-start)/1000):-1LL,(firstQueue&&turnEnd)?(long long)((firstQueue-turnEnd)/1000):-1LL); fflush(stdout); return ok;
}


static void *lmBlob=nullptr;
static klm *lmResident=nullptr;
static void releaseLM() { klm_close(lmResident); lmResident=nullptr; free(lmBlob); lmBlob=nullptr; }
static bool prepareLM() {
    if(lmResident) return true;
    const auto *part=esp_partition_find_first(ESP_PARTITION_TYPE_DATA,(esp_partition_subtype_t)0x43,"tiny_lm");
    if(!part || part->size<LM_COMPRESSED_BYTES) {printf("LM_ERROR partition\n");return false;}
    const void *src=nullptr;
    esp_partition_mmap_handle_t handle;
    if(esp_partition_mmap(part,0,LM_COMPRESSED_BYTES,ESP_PARTITION_MMAP_DATA,&src,&handle)!=ESP_OK) return false;
    lmBlob=heap_caps_aligned_alloc(16,LM_RAW_BYTES,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    if(!lmBlob) {esp_partition_munmap(handle);printf("LM_ERROR allocation\n");return false;}
    size_t out=0;
    if(esp_rom_crc32_le(0,(const uint8_t*)src,LM_COMPRESSED_BYTES)==LM_COMPRESSED_CRC)
        out=tinfl_decompress_mem_to_mem(lmBlob,LM_PACKED_BYTES,src,LM_COMPRESSED_BYTES,TINFL_FLAG_PARSE_ZLIB_HEADER);
    esp_partition_munmap(handle);
    lmResident=out==LM_PACKED_BYTES && lm_unpack_inplace((uint8_t*)lmBlob,LM_RAW_BYTES,out)?klm_open(lmBlob,LM_RAW_BYTES):nullptr;
    if(!lmResident) {releaseLM();printf("LM_ERROR load %zu\n",out);return false;}
    return true;
}
static bool lmReply(const std::string &question, std::string &answer,bool context=false) {
    const int64_t begin=esp_timer_get_time();
    const bool cached=lmResident!=nullptr;
    if(!prepareLM()) return false;
    klm *m=lmResident; klm_reset(m);
    const int64_t ready=esp_timer_get_time();
    int ids[82],n=klm_encode(m,question.c_str(),ids,82),token=-1,count=0;char response[384]={};
    // The model has 96 positions. Keep 40 response tokens available when
    // history is added; oversized/unsupported history falls back to current text.
    if(context&&(n<0||n>56)) {printf("MEMORY_CONTEXT skipped tokens=%d\n",n);fflush(stdout);return false;}
    int64_t first=ready;
    if(n>0) {
        int i=0;
        while(n-i>KLM_BATCH) { if(klm_prefill(m,ids+i,KLM_BATCH)<0) {i=n;break;} i+=KLM_BATCH;vTaskDelay(1); }
        if(i<n) token=klm_prompt(m,ids+i,n-i,nullptr);
        first=esp_timer_get_time();
        while(token>=0 && token!=3 && count<40) {
            if(klm_append(m,token,response,sizeof(response))) {token=-1;break;}
            ++count;token=klm_step(m,token,nullptr);vTaskDelay(1);
        }
    }
    bool ok=token==3 && count>0;
    int64_t end=esp_timer_get_time();
    printf("LM %s cached=%d load_ms=%lld prefill_ms=%lld decode_ms=%lld tokens=%d loops=%d psram=%u %s\n",
      ok?"OK":"ERROR",int(cached),(long long)((ready-begin)/1000),(long long)((first-ready)/1000),(long long)((end-first)/1000),
      count,klm_refinements(m),(unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM),response);
    fflush(stdout);
    if(ok) answer=response;
    return ok;
}
static void proactive(bool speak){
    proactiveDue=0;
    int i=semantic.choose();
    if(i<0){printf("PROACTIVE none\n");fflush(stdout);return;}
    std::string topic=semantic.topic(i),reply;
    // The small single-turn model generates a candidate from the known
    // interest. Never fabricate a remembered event; fall back to a relevant
    // open question if the candidate loses the selected subject.
    bool generated=lmReply(topic+"がすき",reply)&&reply.find(topic)!=std::string::npos;
    if(!generated)reply=topic+"のはなし、もっときかせて。";
    printf("PROACTIVE mode=%s topic=%s reply=%s\n",generated?"llm":"grounded",topic.c_str(),reply.c_str());fflush(stdout);
    if(speak){
        displayHeard("",true);pendingReply=reply;
        if(!echoSpeech(reply,true,35)){show("Playback error","Press again");return;}
        show("Press to talk","Ready");
        lastProactive=esp_timer_get_time();
    }
    semantic.offered(i);semanticSave();
}
static void converse(const std::string &question,bool speak) {
    displayHeard(question,true);
    std::string reply;
    if(semantic.observe(question))semanticSave();
    auto p=memory.plan(question);
    printf("MEMORY use=%s available=%d\n",RecentDialogue::kind(p.use),memory.available());fflush(stdout);
    bool ok=false;
    auto remembered=semantic.answer(question);
    if(!remembered.empty()){
        reply=remembered;ok=true;printf("SEM_REPLY %s\n",reply.c_str());fflush(stdout);
    }else if(p.use==RecentDialogue::Use::RecallUser||p.use==RecentDialogue::Use::RecallAssistant||p.use==RecentDialogue::Use::NoHistory){
        reply=p.text;ok=true;printf("MEMORY_REPLY %s\n",reply.c_str());fflush(stdout);
    }else if(p.use==RecentDialogue::Use::Context){
        ok=lmReply(p.text,reply,true);
        if(!ok){printf("MEMORY_CONTEXT fallback\n");fflush(stdout);ok=lmReply(question,reply);}
    }else ok=lmReply(question,reply);
    if(ok) {
        pendingReply=reply;
        const bool played=speak?echoSpeech(reply,true):(displayReply(false),true);
        if(played){memory.remember(question,reply);if(speak&&semantic.choose()>=0&&(!lastProactive||esp_timer_get_time()-lastProactive>60000000))proactiveDue=esp_timer_get_time()+25000000;}
        if(textMode){printf("DISPLAY_OK heard_pages=%u reply_pages=%u\n",pagesFor(wrapText(heardText)),pagesFor(wrapText(replyText)));fflush(stdout);}
        show(played?"Offline AI Talk":"Playback error",played?"Speak to talk":"Press again");
    } else show("Try again","Model error");
}
static void decode(const float *p,int n,bool speak,bool silentReply=false) {
    char text[512]={}; int64_t t=esp_timer_get_time();
    bool ok=ralomi_open() && ralomi_decode_open(p,n,text,sizeof(text),nullptr,nullptr); ralomi_close();
    if(!ok && lmResident) {releaseLM();printf("ASR_RETRY without resident LM\n");ok=ralomi_open() && ralomi_decode_open(p,n,text,sizeof(text),nullptr,nullptr);ralomi_close();}
    printf("TEXT %s elapsed_ms=%lld %s\n",ok?"OK":"EMPTY",(long long)((esp_timer_get_time()-t)/1000),text); fflush(stdout);
    if(ok && (speak||silentReply)) converse(text,speak&&!quietOutput);
    else if(ok) displayHeard(text,false);
    else {heardText.clear();replyText.clear();pendingReply.clear();show("Try again","No recognition");}
}
static Utterance::Result vadFrames(Utterance &vad,const int16_t *stereo,int begin,int end) {
    auto r=Utterance::Result::More;
    for(int at=begin;at<end && r==Utterance::Result::More;at+=Utterance::samples)
        r=vad.push(stereo+2*at);
    return r;
}
static void finishCapture(Utterance &vad,const std::vector<int16_t>&stereo,std::vector<float>&mono,Utterance::Result result,int64_t captureStart,int empty) {
    int start=vad.firstSample(),count=vad.endSample()-start,pad=vad.padSamples();
    if(count<640||pad+count>int(mono.size())) {show("Try again","Too short");return;}
    printf("VAD_END %s elapsed_ms=%d kept_ms=%d wall_ms=%lld queue_empty=%d tail_ms=%d\n",
      result==Utterance::Result::End?"pause":"limit",vad.analyzedMs(),count*1000/rate,(long long)((turnEnd-captureStart)/1000),empty,vad.analyzedMs()-vad.endSample()*1000/rate+Utterance::tailFrames*20);fflush(stdout);
    std::fill_n(mono.data(),pad,0.f);
    conditionForAsr(stereo.data()+start*2,count,mono.data()+pad);
    count=vad.pause().compact(mono.data()+pad,count);
    recoverQuietEnd(mono.data(),count+pad);
    const auto span=asrSpan(mono.data(),count+pad); show("Recognizing...","");
    decode(span.data,span.samples,true);
}
static void micCapture(std::vector<int16_t>& stereo,std::vector<float>& mono) {
    micControl.manualPrep();syncMic();
    proactiveDue=0;turnEnd=0; heardText.clear();replyText.clear();pendingReply.clear();show("Wait...",""); M5.Speaker.end(); auto mc=M5.Mic.config(); mc.input_channel=m5::input_stereo; mc.sample_rate=rate; M5.Mic.config(mc);
    std::fill(stereo.begin(),stereo.end(),0);
    Utterance vad; if(!vad.init() || !M5.Mic.begin() || !configureMicCodec()) { M5.Mic.end(); micControl.stopped();syncMic();show("MIC ERROR","Press again"); return; }
    auto queue=[&](int off) {return off+block<=cap && M5.Mic.record(stereo.data()+2*off,2*block,rate,true);};
    auto wait=[&](size_t outstanding) {int64_t deadline=esp_timer_get_time()+900000;while(M5.Mic.isRecording()>=outstanding) {if(esp_timer_get_time()>deadline)return false;vTaskDelay(1);}return true;};
    // Two independent queued requests maintain gap-free capture.
    if(!queue(0)||!queue(block)||!wait(2)) {M5.Mic.end();micControl.stopped();syncMic();show("MIC ERROR","Press again");return;}
    int consumed=0,queued=2*block,empty=0;
    vad.calibrate(stereo.data(),block/Utterance::samples);
    micControl.detected();syncMic();show("Listening...","Speak now");printf("MIC_READY noise=%.1f\n",vad.noiseRms());fflush(stdout);
    const int64_t captureStart=esp_timer_get_time();
    auto result=Utterance::Result::More;
    while(consumed+block<=cap && result==Utterance::Result::More) {
        if(consumed && !wait(2)) {result=Utterance::Result::Error;break;}
        if(!M5.Mic.isRecording()) ++empty;
        if(queued+block<=cap) {if(!queue(queued)){result=Utterance::Result::Error;break;}queued+=block;}
        bool before=vad.started();
        result=vadFrames(vad,stereo.data(),consumed,consumed+block);consumed+=block;
        if(!before && vad.started()) {printf("VAD_START elapsed_ms=%d\n",vad.analyzedMs());fflush(stdout);}
    }
    turnEnd=esp_timer_get_time();M5.Mic.end();micControl.stopped();syncMic();
    if(result==Utterance::Result::Silence||!vad.started()) {printf("VAD_END no_speech elapsed_ms=%d\n",vad.analyzedMs());fflush(stdout);show("Try again","No speech");return;}
    if(result==Utterance::Result::Error) {printf("VAD_END error\n");show("MIC ERROR","Press again");return;}
    finishCapture(vad,stereo,mono,result,captureStart,empty);
}
// Two independent DMA destination blocks; only copy a completed request.
// All inference and playback run after the microphone is stopped.
static EXT_RAM_BSS_ATTR int16_t autoBlocks[2][block*2];
struct AutoCapture {
    Utterance vad;
    bool active=false;
    int next=0, count=0, warm=0; unsigned quietWindows=0;
    int64_t startedAt=0, lastBlock=0, retryAt=0;
    bool queue(int i){return M5.Mic.record(autoBlocks[i],block*2,rate,true);}
    void stop(){
        if(active)M5.Mic.end();
        active=false;micControl.stopped();syncMic();
    }
    bool resetVad(){vad=Utterance{};vad.automatic();return vad.init();}
    bool start(){
        if(active)return true;
        if(esp_timer_get_time()<retryAt)return false;
        M5.Speaker.end();
        auto mc=M5.Mic.config();mc.input_channel=m5::input_stereo;mc.sample_rate=rate;M5.Mic.config(mc);
        if(!resetVad()||!M5.Mic.begin()||!configureMicCodec()||!queue(0)||!queue(1)){
            M5.Mic.end();micControl.stopped();syncMic();retryAt=esp_timer_get_time()+1500000;printf("AUTO_MIC_ERROR\n");fflush(stdout);return false;
        }
        active=true;next=count=0;warm=6;startedAt=lastBlock=esp_timer_get_time();
        printf("AUTO_READY muted=%d\n",quietOutput);fflush(stdout);return true;
    }
    bool speech()const{return active&&vad.started();}
    // Return true only for a completed, automatically detected utterance.
    bool tick(std::vector<int16_t>&stereo,std::vector<float>&mono,bool &onset){
        onset=false;
        if(!active)return false;
        size_t pending=M5.Mic.isRecording();
        if(pending>=2){
            if(esp_timer_get_time()-lastBlock>900000){stop();retryAt=esp_timer_get_time()+1000000;printf("AUTO_MIC_TIMEOUT\n");fflush(stdout);}
            return false;
        }
        if(count+block>cap){stop();return false;}
        int16_t *dest=stereo.data()+2*count;
        std::memcpy(dest,autoBlocks[next],sizeof(autoBlocks[0]));
        if(!queue(next)){stop();return false;}
        next^=1;lastBlock=esp_timer_get_time();
        bool blockPrime=false;
        if(warm>0){--warm;return false;} // Suppress codec gain/AGC settling.
        // Use 320ms of stable input to seed the ambient floor. The samples
        // remain in the history and are evaluated together, not discarded.
        if(count<4*block){
            count+=block;
            if(count<4*block)return false;
            startedAt=esp_timer_get_time()-int64_t(count)*1000000/rate;
            vad.calibrate(stereo.data(),count/Utterance::samples);
            printf("AUTO_CALIBRATE noise=%.1f\n",vad.noiseRms());fflush(stdout);
            count=0;blockPrime=true;
        }
        bool before=vad.started();
        int consumed=blockPrime?4*block:block;
        auto result=vadFrames(vad,stereo.data(),count,count+consumed);
        count+=consumed;
        if(!before&&vad.started()){
            onset=true;proactiveDue=0;heardText.clear();replyText.clear();pendingReply.clear();
            micControl.detected();syncMic();
            show("Listening...","Speak now");printf("AUTO_VAD_START elapsed_ms=%d noise=%.1f level=%.1f\n",vad.analyzedMs(),vad.noiseRms(),vad.levelRms());fflush(stdout);
        }
        if(blockPrime&&!vad.started()&&result==Utterance::Result::More){
            micControl.primed();syncMic();show("Offline AI Talk","Speak to talk");
        }
        if(result==Utterance::Result::Silence){
#ifdef ATOM_HANDSFREE_QUIET_BOOT
            printf("AUTO_IDLE windows=%u noise=%.1f pending=%u\n",++quietWindows,vad.noiseRms(),unsigned(pending));fflush(stdout);
#endif
            // No utterance in this window: retain the last 400 ms so a
            // phrase crossing the reset boundary is not cut off.
            int keep=std::min(count,Utterance::preRollFrames*Utterance::samples);
            std::memmove(stereo.data(),stereo.data()+2*(count-keep),2*keep*sizeof(int16_t));
            if(!resetVad()){stop();return false;}
            vad.calibrate(stereo.data(),keep/Utterance::samples);
            vadFrames(vad,stereo.data(),0,keep);count=keep;
            startedAt=esp_timer_get_time()-int64_t(keep)*1000000/rate;return false;
        }
        if(result==Utterance::Result::Error){stop();show("MIC ERROR","Auto retry");return false;}
        if(result!=Utterance::Result::More&&vad.started()){
            turnEnd=esp_timer_get_time();stop();
            printf("AUTO_VAD_END\n");fflush(stdout);
            finishCapture(vad,stereo,mono,result,startedAt,0);return true;
        }
        return false;
    }
};

static bool readExact(uint8_t *p,size_t n) {size_t done=0;while(done<n){int got=usb_serial_jtag_read_bytes(p+done,n-done,pdMS_TO_TICKS(2000));if(got<=0)return false;done+=got;}return true;}
static void toggleDisplay() {
    if(!textMode){
        face::setVisible(false); // ACK occurs only after any LCD transfer.
        textMode=true;
        M5.Display.setTextWrap(false);
        show("Offline AI Talk","Hold: face");
    }else{
        textMode=false;
        face::set(face::State::Idle);
        face::setVisible(true);
    }
    printf("UI_MODE %s\n",textMode?"text":"face");fflush(stdout);
}
static void task(void*) {
    const int64_t guideShown=drawStartupGuide();
    semanticInit();
    printf("CHIBITALK BOOT model=%d PSRAM=%u\n",asr6_warmup(),(unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM)); fflush(stdout);
    std::vector<int16_t> stereo(cap*2); std::vector<float> mono(cap);
    show("Starting...","Loading AI");
    int64_t ready=esp_timer_get_time(); bool cached=prepareLM();printf("LM_PRELOAD ok=%d elapsed_ms=%lld psram=%u\n",cached,(long long)((esp_timer_get_time()-ready)/1000),(unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));fflush(stdout);
    while(esp_timer_get_time()-guideShown<4500000) vTaskDelay(pdMS_TO_TICKS(20));
    show("Offline AI Talk","Press to start");
    face::setVisible(true);
    printf("STARTUP_GUIDE done elapsed_ms=%lld\n",(long long)((esp_timer_get_time()-guideShown)/1000));
    printf("UI_MODE face\n");fflush(stdout);
    ButtonGesture button;AutoCapture autoMic;int64_t resumeAt=0;
    motion::Behavior body;motion::Vec accel{};bool imuSample=false;uint32_t lastImu=0,imuCount=0;
    auto imuType=M5.Imu.getType();
    printf("IMU_INIT enabled=%d type=%d\n",M5.Imu.isEnabled(),int(imuType));fflush(stdout);
    auto bodyActivity=[&](){body.activity(uint32_t(esp_timer_get_time()/1000));face::setMotion(body.pose());};
    M5.update();button.resetAfterBusy(M5.BtnA.isPressed());
    auto apply=[&](ButtonGesture::Action action){
        autoMic.stop();bodyActivity();
        if(action==ButtonGesture::Action::Toggle) toggleDisplay();
        else if(action==ButtonGesture::Action::Talk){
            setHandsFree(!micControl.enabled());show(micControl.enabled()?"Offline AI Talk":"Mic paused",micControl.enabled()?"Speak to talk":"Press to resume");
            printf("HANDS_FREE %d\n",micControl.enabled());fflush(stdout);
        }
        resumeAt=esp_timer_get_time()+350000;bodyActivity();
    };
    for(;;){
        M5.update();
        if(textMode)tickTranscript();
        uint32_t now=uint32_t(esp_timer_get_time()/1000);
        auto action=button.update(M5.BtnA.isPressed(),now);
        if(action!=ButtonGesture::Action::None){proactiveDue=0;apply(action);continue;}
        if(M5.Imu.isEnabled()&&now-lastImu>=40){
            lastImu=now;
            if(M5.Imu.getAccel(&accel.x,&accel.y,&accel.z)){
                imuSample=true;++imuCount;
                motion::Pose before=body.pose(),after=body.sample(now,accel);
                face::setMotion(after);
                if(before.mode!=after.mode){printf("IMU_REACTION state=%s samples=%lu delta=%.3f\n",motion::name(after.mode),(unsigned long)imuCount,body.delta());fflush(stdout);}
                if(after.mode==motion::Mode::Sleep)proactiveDue=0;
            }
        }
        if(M5.BtnA.isPressed())autoMic.stop();
        else if(micControl.enabled()&&esp_timer_get_time()>=resumeAt){
            autoMic.start();bool onset=false;
            if(autoMic.tick(stereo,mono,onset)){
                bodyActivity();resumeAt=esp_timer_get_time()+350000;
                M5.update();button.resetAfterBusy(M5.BtnA.isPressed());continue;
            }
            if(onset)bodyActivity();
        }
        if(micControl.enabled()&&proactiveDue&&esp_timer_get_time()>=proactiveDue&&!M5.BtnA.isPressed()&&!autoMic.speech()){
            autoMic.stop();bodyActivity();proactive(!quietOutput);bodyActivity();M5.update();button.resetAfterBusy(M5.BtnA.isPressed());resumeAt=esp_timer_get_time()+350000;continue;
        }
        uint8_t h[4]; if(usb_serial_jtag_read_bytes(h,1,pdMS_TO_TICKS(10))!=1)continue;
        autoMic.stop(); // USB diagnostics share the capture buffers.
        resumeAt=esp_timer_get_time()+350000;
        if(h[0]=='H'&&readExact(h+1,2)){
            if(!memcmp(h,"HFA",3))setHandsFree(true);
            else if(!memcmp(h,"HFS",3)){setHandsFree(false);proactiveDue=0;}
            else if(!memcmp(h,"HFM",3))quietOutput=true;
            else if(!memcmp(h,"HFU",3))quietOutput=false;
            printf("HANDS_FREE %d muted=%d\n",micControl.enabled(),quietOutput);fflush(stdout);
        }
        else
        if(h[0]=='B' && readExact(h+1,2) && !memcmp(h,"BTN",3)){
            // USB synthetic button trace: exercise the actual reducer and mode
            // dispatch. Does not replace physical switch testing.
            uint8_t z[2];if(!readExact(z,2))continue;
            unsigned len=z[0]|(z[1]<<8);
            ButtonGesture simulated;
            for(unsigned t=0;t<len;t+=20)apply(simulated.update(true,t));
            apply(simulated.update(false,len));
        }
        else if(h[0]=='S' && readExact(h+1,2) && !memcmp(h,"SEM",3))semanticStatus();
        else if(h[0]=='N' && readExact(h+1,2) && !memcmp(h,"NXT",3))proactive(false);
        else if(h[0]=='C' && readExact(h+1,2)){
            if(!memcmp(h,"CLR",3)){memory.clear();printf("MEMORY_CLEARED\n");fflush(stdout);}
            else if(!memcmp(h,"CLM",3)){semantic.clear();proactiveDue=0;semanticSave();printf("SEM_CLEARED\n");fflush(stdout);}
        }
        else if(h[0]=='M' && readExact(h+1,2) && !memcmp(h,"MIC",3)){bodyActivity();micCapture(stereo,mono);bodyActivity();}
        else if(h[0]=='I' && readExact(h+1,3)){
            if(!memcmp(h,"INFO",4)){printf("READY model=%d psram=%u internal=%u ui=%s\n",asr6_warmup(),(unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM),(unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),textMode?"text":"face");fflush(stdout);}
            else if(!memcmp(h,"IMUS",4)){auto p=body.pose();printf("IMU_STATUS valid=%d type=%d samples=%lu x=%.4f y=%.4f z=%.4f norm=%.4f state=%s gaze=%d,%d\n",imuSample&&body.valid(),int(imuType),(unsigned long)imuCount,accel.x,accel.y,accel.z,motion::length(accel),motion::name(p.mode),p.gazeX,p.gazeY);fflush(stdout);}
            else if(!memcmp(h,"IMUT",4)){
                // Deterministic simulated sensor trace using the same reducer
                // and face renderer; not a measurement of actual motion.
                motion::Behavior probe;unsigned pass=0;
                auto verify=[&](motion::Mode expected){auto p=probe.pose();if(p.mode==expected)++pass;face::setMotion(p);printf("IMU_SIM expected=%s actual=%s\n",motion::name(expected),motion::name(p.mode));fflush(stdout);vTaskDelay(pdMS_TO_TICKS(200));};
                probe.sample(0,{0,0,1});
                for(uint32_t t=40;t<=30000;t+=40)probe.sample(t,{0,0,1});
                verify(motion::Mode::Sleep);
                probe.sample(30040,{.26f,0,.96f});verify(motion::Mode::Awake);
                for(uint32_t t=30080;t<=31600;t+=40)probe.sample(t,{.3f,0,.95f});
                verify(motion::Mode::Idle);
                probe.sample(31640,{1,0,1});probe.sample(31680,{.8f,0,1});probe.sample(31720,{-.9f,0,1});verify(motion::Mode::Surprise);
                bodyActivity();printf("IMU_SIM_DONE pass=%u total=4\n",pass);fflush(stdout);
            }
        }
        else if(h[0]=='O' && readExact(h+1,2) && !memcmp(h,"ONE",3)){asr6_threads(1);printf("THREADS 1\n");fflush(stdout);}
        else if(h[0]=='D' && readExact(h+1,2) && !memcmp(h,"DUO",3)){asr6_threads(2);printf("THREADS 2\n");fflush(stdout);}
        else if(h[0]=='L' && readExact(h+1,2) && !memcmp(h,"LMQ",3)){uint8_t len;if(!readExact(&len,1)||!len)continue;char q[256]={};if(readExact((uint8_t*)q,len)){bodyActivity();converse(q,false);bodyActivity();}}
        else if(h[0]=='T' && readExact(h+1,2) && !memcmp(h,"TTS",3))echoSpeech("こんにちは、こよりです。");
        else if(h[0]=='R' && readExact(h+1,3) && (!memcmp(h,"RLMA",4)||!memcmp(h,"RLME",4)||!memcmp(h,"RLMV",4))){
            uint8_t z[5];if(!readExact(z,5))continue;unsigned n=z[0]|(z[1]<<8)|(z[2]<<16)|(z[3]<<24); if(n<640||n>cap)continue;
            if(!readExact((uint8_t*)stereo.data(),n*2))continue;
            printf("USB_CRC %08lx samples=%u\n",(unsigned long)esp_rom_crc32_le(0,(const uint8_t*)stereo.data(),n*2),n);fflush(stdout);
            if(h[3]=='V'){
                // Silent diagnostic: duplicate PCM to stereo and exercise the
                // same endpoint detector and captured-audio inference path.
                for(unsigned j=n;j>0;--j){int16_t x=stereo[j-1];stereo[2*(j-1)]=stereo[2*(j-1)+1]=x;}
                Utterance probe;probe.automatic();auto result=Utterance::Result::More;
                bool before=quietOutput;quietOutput=true;
                if(probe.init()){
                    probe.calibrate(stereo.data(),std::min<int>(4,n/Utterance::samples));
                    for(unsigned pos=0;pos+Utterance::samples<=n&&result==Utterance::Result::More;pos+=Utterance::samples)result=probe.push(stereo.data()+2*pos);
                    printf("AUTO_PROBE onset=%d result=%d kept=%d\n",probe.started(),int(result),probe.endSample()-probe.firstSample());fflush(stdout);
                    if(probe.started()&&(result==Utterance::Result::End||result==Utterance::Result::Limit)){
                        turnEnd=esp_timer_get_time();finishCapture(probe,stereo,mono,result,turnEnd,0);
                    }
                }
                quietOutput=before;
            }else{
                for(unsigned j=0;j<n;++j)mono[j]=stereo[j]/32768.f;
                turnEnd=esp_timer_get_time();
                decode(mono.data(),n,h[3]=='E');
            }
        }
        resumeAt=esp_timer_get_time()+350000;
        M5.update();button.resetAfterBusy(M5.BtnA.isPressed());
    }
}
}
extern "C" void app_main(){
    auto c=M5.config();c.fallback_board=m5::board_t::board_M5AtomS3R;c.external_speaker.atomic_spk=false;c.external_speaker.atomic_echo=true;c.internal_mic=true;M5.begin(c);M5.Speaker.end();
    usb_serial_jtag_driver_config_t config=USB_SERIAL_JTAG_DRIVER_CONFIG_DEFAULT();config.rx_buffer_size=16384;config.tx_buffer_size=8192;ESP_ERROR_CHECK(usb_serial_jtag_driver_install(&config));usb_serial_jtag_vfs_use_driver();
    ESP_ERROR_CHECK(face::start()?ESP_OK:ESP_FAIL);
    xTaskCreatePinnedToCore(task,"chibi",32768,nullptr,5,nullptr,0);
}
