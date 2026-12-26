#include "../firmware/main/semantic_memory.hpp"
#include <cassert>
#include <iostream>
int main(){
 SemanticMemory m;
 assert(!m.observe("ねこがすき？"));assert(!m.observe("きみはねこがすき"));assert(m.choose()<0);
 assert(m.observe("わたしのなまえはふじい"));assert(m.answer("わたしのなまえは？")=="ふじいだよ。");
 assert(m.observe("ねこがすき"));assert(m.observe("ねこがすき"));assert(m.observe("いぬがすき"));
 assert(m.topic(m.choose())=="ねこ");m.offered(m.choose());assert(m.topic(m.choose())=="いぬ");
 assert(m.observe("ねこがすきじゃない"));assert(m.topic(m.choose())=="いぬ");
 assert(m.observe("わたしのなまえはたろう"));assert(m.answer("わたしのなまえは？")=="たろうだよ。");
 SemanticMemory b;assert(b.load(m.data));assert(b.answer("わたしのなまえは？")=="たろうだよ。");assert(b.topic(b.choose())=="いぬ");
 b.clear();assert(!b.answer("わたしのなまえは？").size()&&b.choose()<0);
 std::cout<<"SEMANTIC PASS persistent record, corrections, recall and diversity. bytes="<<sizeof(m.data)<<"\n";
}
