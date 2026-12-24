#pragma once
#include <cstdint>

// A drag handoff must survive unrelated focus/menu updates. Matching leases
// also keep a completed transfer from releasing a newer gesture's guard.
class DragGuard {
public:
    void update(unsigned command,uint64_t token){
        if(!token)return;
        if(command==1||command==3){lease=token;armed=command==1;blocked=command==3;}
        else if(token==lease){
            if(command==0){lease=0;armed=blocked=false;}
            else if(command==2){armed=false;blocked=true;}
        }
    }
    bool crossBoundary(){if(!armed)return false;armed=false;blocked=true;return true;}
    bool armed=false,blocked=false;
private:
    uint64_t lease=0;
};
