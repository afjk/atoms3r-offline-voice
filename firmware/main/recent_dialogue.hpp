#pragma once
#include <string>
#include <initializer_list>

// The most recently completed turn, device RAM only. The tiny model was
// trained for single-turn prompts, so do not prepend history indiscriminately.
class RecentDialogue {
public:
    enum class Use { None, Context, RecallUser, RecallAssistant, NoHistory };
    struct Plan { Use use; std::string text; };
    void clear(){ user_.clear(); assistant_.clear(); }
    bool available() const {return !user_.empty()&&!assistant_.empty();}
    void remember(const std::string& user,const std::string& assistant){
        if(user.empty()||assistant.empty())return;
        // Do not retain a partial utterance as if it were an exact memory.
        if(user.size()>384||assistant.size()>384){clear();return;}
        user_=user;assistant_=assistant;
    }
    Plan plan(const std::string& next) const {
        const auto q=kana(next);
        const bool shortQuestion=q.size()<=78;
        const bool refersBack=containsAny(q,{"さっき","まえのはなし","さきほど","いまのはなし","いまなんて","いまなに","ぜんかい"});
        const bool recallsWords=containsAny(q,{"なんていっ","なにをいっ","なにがすきって","どこにいるって","っていった","っていってた","おぼえてる","おぼえている","なにをはなした"});
        // Explicit requests to recall what was said should quote the actual
        // preceding words, not ask a small model to invent a memory.
        if((shortQuestion&&recallsWords)||(refersBack&&containsAny(q,{"はなした","いった","いってた","おぼえ"}))){
            if(!available())return {Use::NoHistory,"まだまえのかいわはおぼえていないよ。"};
            const bool ai=containsAny(q,{"きみ","あなた","こより","すたっくちゃん","えーあい","ai"});
            return {ai?Use::RecallAssistant:Use::RecallUser, "さっき、"+withoutEnd(ai?assistant_:user_)+(ai?"っていったよ。":"っていってたよ。")};
        }
        if(!available())return {Use::None,next};
        const auto bare=withoutEnd(q);
        const bool selfName=(bare=="わたしのなまえは"||bare=="ぼくのなまえは"||bare=="おれのなまえは"||bare=="わたしのなまえ"||bare=="ぼくのなまえ"||(startsAny(q,{"わたしのなまえは","ぼくのなまえは","おれのなまえは"})&&q.size()<=48&&endsQuestion(q)));
        const bool followup=shortQuestion&&startsAny(q,{"それ","その","あれ","どうして","なんで","なぜ","どんな","じゃあ","じゃあねえ","それで","つづき","もっと","あしたは","そしたら"});
        if(refersBack||selfName||followup){
            // Keep the question and actual last turn; one normal separator
            // between sentences, not invented role tokens the model never saw.
            return {Use::Context, withoutEnd(user_)+"。"+withoutEnd(assistant_)+"。"+next};
        }
        return {Use::None,next};
    }
    static std::string normalized(const std::string&s){return withoutEnd(kana(s));}
    static const char* kind(Use u){
        switch(u){case Use::Context:return "context";case Use::RecallUser:return "recall_user";case Use::RecallAssistant:return "recall_assistant";case Use::NoHistory:return "no_history";default:return "none";}
    }
private:
    std::string user_,assistant_;
    static bool containsAny(const std::string&s,std::initializer_list<const char*> keys){for(auto k:keys)if(s.find(k)!=std::string::npos)return true;return false;}
    static bool startsAny(const std::string&s,std::initializer_list<const char*> keys){for(auto k:keys)if(s.rfind(k,0)==0)return true;return false;}
    static bool endsQuestion(const std::string&s){return !s.empty()&&(s.back()=='?'||(s.size()>=3&&s.compare(s.size()-3,3,"？")==0));}
    static std::string withoutEnd(std::string s){
        while(!s.empty()){if(s.back()=='?'||s.back()=='!'||s.back()=='.'){s.pop_back();continue;}if(s.size()>=3&&(s.compare(s.size()-3,3,"。")==0||s.compare(s.size()-3,3,"？")==0||s.compare(s.size()-3,3,"！")==0||s.compare(s.size()-3,3,"、")==0)){s.resize(s.size()-3);continue;}break;}return s;
    }
    static std::string kana(const std::string&s){
        std::string out;
        for(size_t i=0;i<s.size();){
            unsigned char c=s[i];if(c<128){out.push_back(c>='A'&&c<='Z'?char(c+32):char(c));++i;continue;}
            if(c>=0xe0&&c<=0xef&&i+2<s.size()){
                unsigned cp=((c&15)<<12)|((static_cast<unsigned char>(s[i+1])&63)<<6)|(static_cast<unsigned char>(s[i+2])&63);
                if(cp>=0x30a1&&cp<=0x30f6){cp-=0x60;out.push_back(char(0xe0|(cp>>12)));out.push_back(char(0x80|((cp>>6)&63)));out.push_back(char(0x80|(cp&63)));}
                else {out.append(s,i,3);}
                i+=3;
            }else{out.push_back(s[i++]);}
        }return out;
    }
};
