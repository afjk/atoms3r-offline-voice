#pragma once
#include <cstring>
#include <cstdint>
#include <string>
#include <algorithm>
#include "recent_dialogue.hpp"

class SemanticMemory {
public:
    static constexpr unsigned N=6, textMax=48;
    struct Topic {char text[textMax+1]; int8_t weight; uint8_t evidence,offered;};
    struct Data {uint32_t magic;char name[textMax+1];Topic topics[N];uint8_t nameEvidence,last;};
    static constexpr uint32_t version=0x53454d31;
    Data data{};
    SemanticMemory(){clear();}
    void clear(){data=Data{};data.magic=version;data.last=N;}
    bool load(const Data&d){
        if(d.magic!=version||d.last>N||!memchr(d.name,0,sizeof(d.name)))return false;
        for(const auto&t:d.topics){if(!memchr(t.text,0,sizeof(t.text))||t.weight< -3||t.weight>5)return false;}
        data=d;return true;
    }
    bool observe(const std::string&heard){
        auto q=RecentDialogue::normalized(heard);
        if(q.empty()||question(heard,q))return false;
        // Only explicit first-person statements, never infer a permanent
        // interest from a single question or from AI-generated text.
        if(starts(q,"きみ")||starts(q,"あなた")||starts(q,"すたっくちゃん"))return false;
        for(const char*p:{"わたしのなまえは","ぼくのなまえは","おれのなまえは"}){
            if(!starts(q,p))continue;
            std::string value=trim(q.substr(strlen(p)));
            if(!valid(value))return false;
            if(value==data.name){if(data.nameEvidence<255){++data.nameEvidence;return true;}return false;}
            copy(data.name,value);data.nameEvidence=1;return true;
        }
        for(const char*p:{"わたしは","ぼくは","おれは","わたしも","ぼくも","おれも"})if(starts(q,p)){q.erase(0,strlen(p));break;}
        struct Pattern {const char*end;int8_t sign;};
        static constexpr Pattern patterns[]={
            {"がすきじゃない",-1},{"はすきじゃない",-1},{"がすきではない",-1},{"はすきではない",-1},
            {"がきらい",-1},{"はきらい",-1},{"がきらいだよ",-1},{"がきらいです",-1},
            {"がすき",1},{"はすき",1},{"もすき",1},{"がすきだよ",1},{"がすきです",1},
            {"はすきだよ",1},{"はすきです",1},{"がだいすき",1},{"がだいすきです",1},
            {"にきょうみがある",1},{"にきょうみがあるよ",1},{"にきょうみがあります",1}
        };
        for(const auto&p:patterns){
            if(!ends(q,p.end))continue;
            std::string t=q.substr(0,q.size()-strlen(p.end));if(!valid(t))return false;
            int slot=-1;for(unsigned i=0;i<N;i++)if(t==data.topics[i].text){slot=i;break;}
            if(slot<0){for(unsigned i=0;i<N;i++)if(!data.topics[i].text[0]){slot=i;break;}}
            if(slot<0){slot=0;for(unsigned i=1;i<N;i++)if(data.topics[i].evidence<data.topics[slot].evidence)slot=i;}
            Topic&v=data.topics[slot];bool same=t==v.text;if(!same){v=Topic{};copy(v.text,t);}
            int w=same&&((v.weight>0)==(p.sign>0))?v.weight+p.sign:2*p.sign;
            w=std::clamp(w,-3,5);v.weight=static_cast<int8_t>(w);
            if(v.evidence<255)++v.evidence;
            return true;
        }
        return false;
    }
    std::string answer(const std::string&raw)const{
        auto q=RecentDialogue::normalized(raw);
        if(q=="わたしのなまえは"||q=="ぼくのなまえは"||q=="おれのなまえは"||q=="わたしのなまえ"||q=="ぼくのなまえ"){
            if(data.name[0])return std::string(data.name)+"だよ。";
            return {};
        }
        if((starts(q,"わたし")||starts(q,"ぼく")||starts(q,"おれ"))&&(q.find("なにがすき")!=std::string::npos||q.find("すきなもの")!=std::string::npos||q.find("なににきょうみ")!=std::string::npos)){
            int best=choose(false);if(best>=0)return std::string(data.topics[best].text)+"がすきっていってたね。";
        }
        // Explicit corrections take effect on the next autonomous selection.
        return {};
    }
    int choose(bool diverse=true)const{
        int best=-1,score=-10000;
        for(unsigned i=0;i<N;i++){auto&t=data.topics[i];if(!t.text[0]||t.weight<=0)continue;
            int value=t.weight*16-(diverse?t.offered*8:0)-(diverse&&i==data.last?1000:0);
            if(value>score){score=value;best=i;}
        }
        return best;
    }
    void offered(unsigned i){if(i<N){auto&t=data.topics[i];if(t.offered<255)++t.offered;data.last=i;}}
    std::string topic(unsigned i)const{return i<N?data.topics[i].text:"";}
private:
    static bool starts(const std::string&s,const char*p){return s.rfind(p,0)==0;}
    static bool ends(const std::string&s,const char*p){size_t n=strlen(p);return s.size()>=n&&s.compare(s.size()-n,n,p)==0;}
    static std::string trim(std::string s){for(auto p:{"といいます","ともうします","です","だよ","だ"})if(ends(s,p)){s.resize(s.size()-strlen(p));break;}return s;}
    static bool question(const std::string&raw,const std::string&q){return ends(raw,"?")||ends(raw,"？")||ends(q,"かな")||ends(q,"ですか")||ends(q,"なの")||ends(q,"かも")||ends(q,"とは");}
    static bool valid(const std::string&s){
        // Koyori and the tiny LLM take kana, not arbitrary kanji strings.
        if(s.empty()||s.size()>textMax||s.size()%3)return false;
        for(size_t i=0;i<s.size();i+=3){const auto*p=(const unsigned char*)s.data()+i;unsigned cp=((p[0]&15)<<12)|((p[1]&63)<<6)|(p[2]&63);
            if(p[0]<0xe0||p[0]>0xef||(p[1]&0xc0)!=0x80||(p[2]&0xc0)!=0x80||!((cp>=0x3041&&cp<=0x3096)||cp==0x30fc))return false;}
        return true;
    }
    template<size_t S>static void copy(char(&out)[S],const std::string&s){memset(out,0,S);memcpy(out,s.data(),std::min(S-1,s.size()));}
};
