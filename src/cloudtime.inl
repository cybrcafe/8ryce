// A wall clock only selects which frame to display. Shaders always receive
// absolute time, so a dropped preview frame never changes exported motion.
struct CloudClock {
    static constexpr UINT_PTR timer=0x8c11;
    bool playing=false;
    ULONGLONG epoch=0;
    int startFrame=0;
    void pause(HWND window){
        if(playing)KillTimer(window,timer);
        playing=false;
    }
    void toggle(HWND window,CloudState& state){
        if(playing){pause(window);return;}
        if(state.frame()>=CloudState::last)state.seek(0);
        startFrame=state.frame();epoch=GetTickCount64();
        if(!SetTimer(window,timer,1000/CloudState::fps,nullptr))
            throw std::runtime_error("Unable to start the cloud preview clock.");
        playing=true;
    }
    bool advance(HWND window,CloudState& state){
        if(!playing)return false;
        int last=state.frame();
        auto ticks=(GetTickCount64()-epoch)*CloudState::fps/1000;
        int next=startFrame+int(std::min<ULONGLONG>(CloudState::last,ticks));
        if(next>=CloudState::last)pause(window);
        state.seek(next);
        return state.frame()!=last;
    }
    static std::wstring timecode(const CloudState& state){
        auto frame=state.frame();int sec=frame/CloudState::fps;
        wchar_t t[32]{};
        swprintf_s(t,L"%02d:%02d:%02d.%02d",sec/3600,(sec/60)%60,sec%60,frame%CloudState::fps);
        return t;
    }
    static int scrub(int x,int left,int right){
        return int(std::round(CloudState::last*std::clamp((x-left)/double(std::max(1,right-left)),0.,1.)));
    }
};
