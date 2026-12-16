#include "../src/work_party.h"
#include <cassert>
#include <cmath>

int main(){
    using namespace work_party;
    for(int member=0;member<3;++member){
        assert(lane(member)==lane(member+3));
        assert(distance(-.1f,member)==0.f);
        assert(std::abs(distance(1.1f,member)-1.f)<1e-6f);
        assert(distance(.5f,member)==distance(.5f,member+3));
    }
    assert(lane(0)<lane(1) && lane(1)==0.f && lane(2)==-lane(0));
    assert(distance(.5f,0)<.5f && distance(.5f,1)==.5f && distance(.5f,2)>.5f);
}
