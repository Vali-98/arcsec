#pragma once
#include <array>
#include <algorithm>
#include <vector>

inline constexpr std::array<unsigned,4> streamFrameRates{60,90,120,240};
constexpr bool validFrameRate(unsigned rate){return rate>=24&&rate<=1000;}
inline std::vector<unsigned> frameRatesForMonitor(unsigned nativeRate){
    if(!validFrameRate(nativeRate))nativeRate=60;
    std::vector<unsigned> result;
    for(auto rate:streamFrameRates)if(rate<=nativeRate)result.push_back(rate);
    if(std::find(result.begin(),result.end(),nativeRate)==result.end())result.push_back(nativeRate);
    return result;
}
inline unsigned frameRateForMonitor(unsigned preferred,unsigned nativeRate){
    auto values=frameRatesForMonitor(nativeRate);unsigned selected=values.front();
    for(auto rate:values)if(rate<=preferred)selected=rate;
    return selected;
}
