#include "../firmware/main/recent_dialogue.hpp"
#include <cassert>
#include <iostream>
int main(){
 using U=RecentDialogue::Use;RecentDialogue m;
 assert(m.plan("こんにちは").use==U::None);
 assert(m.plan("さっきなんていった？").use==U::NoHistory);
 m.remember("わたしのなまえはたろう","たろうさんこんにちは。");
 auto q=m.plan("わたしのなまえは？");assert(q.use==U::Context&&q.text.find("たろう")!=std::string::npos);
 assert(m.plan("きみのなまえは？").use==U::None);
 assert(m.plan("ありがとう。").use==U::None);
 m.remember("ねこがすき。","ねこかわいいね。");
 q=m.plan("なにがすきっていった？");assert(q.use==U::RecallUser&&q.text=="さっき、ねこがすきっていってたよ。");
 q=m.plan("きみはさっきなんていった？");assert(q.use==U::RecallAssistant&&q.text=="さっき、ねこかわいいねっていったよ。");
 assert(m.plan("ソレハナニ？").use==U::Context);
 m.remember("いぬがすき","いぬかわいいね。");assert(m.plan("さっきなにをいった？").text.find("いぬ")!=std::string::npos);
 m.clear();assert(!m.available());assert(m.plan("どうして？").use==U::None);
 std::cout<<"PASS recent turn, recall, independent topic and reset\n";
}
