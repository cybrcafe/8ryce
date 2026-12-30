// Materials Lab. The panel reads the local composite, edits a working copy,
// and commits exactly one material assignment when the user accepts.
struct MaterialClip{Scene::Material finish;Scene::TextureEdits edits;};
struct MaterialLab final:Panel {
    using S=Surface;
    using Finish=Scene::Material;
    static constexpr int row[S::Count]={254,272,290,394,412,326,344,308,362,430,322,340,358,376};
    static constexpr int well[6]={133,151,169,188,206,224};
    static constexpr const wchar_t* labels[S::Count]={L"Diffusion",L"Ambience",L"Specularity",
        L"Transparency",L"Reflection",L"Bump height",L"Displacement",L"Metallicity",L"Anisotropy",L"Refraction",
        L"Base Density",L"Edge Softness",L"Fuzzy Factor",L"Quality / Speed"};
    static constexpr const wchar_t* colors[6]={L"Diffuse",L"Ambient",L"Specular",L"Specular halo",L"Transparent",L"Volume"};
    static constexpr int order[S::Count]={S::Diffuse,S::Ambient,S::Specular,S::Metal,S::Bump,S::Displacement,
        S::Anisotropy,S::Transparent,S::Reflect,S::Refract,S::Density,S::Edge,S::Fuzzy,S::Quality};
    bool visible(int i)const{
        if(i>=S::Density)return work.surface.volume;
        return !work.surface.volume||i<=S::Specular;
    }
    static bool linked(int i){return i<=S::Metal||i==S::Density;}
    static constexpr int firstField=3700;
    Finish work{};
    std::optional<MaterialClip>& clipboard;
    int held=-1,startX=0;
    double startValue=0;
    bool hardware=true,qualityTrack=false;
    bool updating=false,compare=false;
    Image back;
    std::wstring hint;
    std::array<Id,4> sources{};
    Scene::TextureEdits edits;
    fs::path data;
    void assign(Finish finish,Scene::TextureEdits changes={}){
        work=std::move(finish);edits=std::move(changes);
        sources={};
        int slot=0;
        auto add=[&](Id id){
            if(id&&slot<4&&std::find(sources.begin(),sources.end(),id)==sources.end())sources[slot++]=id;
        };
        for(int i=0;i<5;i++)add(work.surface.colorSource[i]);
        for(int i:order)if(visible(i)&&linked(i))add(work.surface.source[i]);
    }
    const Texture* lookup(Id id,bool original=false)const{
        if(!id)return nullptr;
        if(!original&&edits.contains(id))return &edits.at(id);
        return scene.textures.contains(id)?&scene.textures.at(id):nullptr;
    }
    Id pictureFile(){
        std::array<wchar_t,32768> path{};
        OPENFILENAMEW dlg{sizeof(dlg)};
        dlg.hwndOwner=window;dlg.lpstrFile=path.data();dlg.nMaxFile=DWORD(path.size());
        dlg.lpstrTitle=L"Load Picture";
        dlg.lpstrFilter=L"Pictures (*.bmp, *.png, *.jpg, *.tif)\0*.bmp;*.png;*.jpg;*.jpeg;*.tif;*.tiff\0\0";
        dlg.Flags=OFN_PATHMUSTEXIST|OFN_FILEMUSTEXIST|OFN_NOCHANGEDIR|OFN_DONTADDTORECENT|OFN_HIDEREADONLY;
        if(!GetOpenFileNameW(&dlg))return 0;
        return scene.addPicture(path.data());
    }
    void trays(){
        for(int k=0;k<4;k++)if(sources[k]){
            int y=42+98*k;
            draw(300,458,y);
            if(scene.pictures.contains(sources[k])){
                auto& map=scene.pictures.at(sources[k]);
                for(int j=0;j<44;j++)for(int i=0;i<44;i++){
                    auto c=map.pixels[(j*map.height/44)*map.width+i*map.width/44];
                    auto lum=((c>>16&255)*77+(c>>8&255)*150+(c&255)*29)>>8;
                    auto pos=(y+23+j)*width+475+i;
                    base.pixels[pos]=c|0xff000000u;
                    base.pixels[pos+49]=0xff000000u|lum*0x010101;
                    base.pixels[pos+98]=0xff000000u|(c>>24)*0x010101;
                }
            }else if(auto t=lookup(sources[k])){
                for(int j=0;j<3;j++)sample::tile(base,*t,-1,475+49*j,y+23,44,0,j);
            }
        }
    }
    void editTray(int k){
        auto id=sources[k];
        if(scene.pictures.contains(id)){
            if(auto chosen=pictureFile()){
                if(work.surface.colorSource[0]==id)work.surface.colorSource[0]=chosen;
                sources[k]=chosen;rebuild();
            }
        }else if(auto t=lookup(id)){
            Texture draft=*t;
            DeepEditor panel(scene,data,draft);panel.show(window);
            if(draft!=*t)edits.insert_or_assign(id,draft);
            rebuild();
        }else if(id)status(L"Unsupported texture type");
    }
    bool chooseTexture(int k,bool diffuse=false){
        scene.loadPresets(data.parent_path()/"Presets"/"Textures"/"Installed");
        HMENU menu=CreatePopupMenu();
        std::vector<Id> list;
        auto prior=sources[k];
        if(prior&&work.surface.colorSource[0]==prior){
            diffuse=true;
            for(int i=1;i<5;i++)if(work.surface.colorSource[i]==prior)diffuse=false;
            for(auto s:work.surface.source)if(s==prior)diffuse=false;
        }
        if(diffuse&&!work.surface.volume&&!scene.active().side){
            AppendMenuW(menu,0,60001,L"Load Picture...");
            if(!scene.pictures.empty()){
                auto pictures=CreatePopupMenu();
                for(auto& [id,map]:scene.pictures){
                    list.push_back(id);
                    AppendMenuA(pictures,id==prior?MF_CHECKED:0,list.size(),map.name.c_str());
                }
                AppendMenuW(menu,MF_POPUP,UINT_PTR(pictures),L"Pictures");
            }
            AppendMenuW(menu,MF_SEPARATOR,0,nullptr);
        }
        for(auto group:{"Scene","Basic","Bump","Clouds","Psychedelic","Rocks","Sand"}){
            std::vector<Id> ids;
            for(auto& [id,t]:scene.textures){
                auto it=scene.libraries.find(id);
                if((it==scene.libraries.end()?std::string("Scene"):it->second)==group)ids.push_back(id);
            }
            if(ids.empty())continue;
            std::sort(ids.begin(),ids.end(),[&](Id a,Id b){
                auto l=lookup(a)->name(),r=lookup(b)->name();return l==r?a<b:l<r;
            });
            HMENU sub=CreatePopupMenu();
            int i=0;
            for(auto id:ids){
                UINT flags=id==sources[k]?MF_CHECKED:0;
                if(i&&i%24==0)flags|=MF_MENUBARBREAK;
                auto label=lookup(id)->name();
                if(i&&lookup(ids[i-1])->name()==label)label+=" ("+std::to_string(i+1)+")";
                list.push_back(id);
                AppendMenuA(sub,flags,list.size(),label.c_str());++i;
            }
            AppendMenuA(menu,MF_POPUP,reinterpret_cast<UINT_PTR>(sub),group);
        }
        POINT p{470,59+98*k};ClientToScreen(window,&p);
        int pick=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_NONOTIFY,p.x,p.y,0,window,nullptr);DestroyMenu(menu);
        if(!pick)return false;
        Id chosen=pick==60001?pictureFile():list.at(pick-1);
        if(!chosen)return false;
        if(prior==chosen)return true;
        if(prior){
            for(int i=0;i<5;++i)if(work.surface.colorSource[i]==prior)work.surface.colorSource[i]=chosen;
            for(int i:order)if(visible(i)&&linked(i)&&work.surface.source[i]==prior)work.surface.source[i]=chosen;
        }
        auto existing=std::find(sources.begin(),sources.end(),chosen);
        if(existing!=sources.end()){
            if(prior){sources[k]=0;return true;}
            status(L"Already loaded. Use its column.");return false;
        }
        sources[k]=chosen;return true;
    }
    bool grid(int x,int y,bool click){
        auto& s=work.surface;
        if(x>=458&&x<635&&y>=42&&y<434){
            int k=(y-42)/98;
            if(!sources[k]){status(L"Use an A-D cell to add a texture");return true;}
            bool replace=(y-42)%98<22&&x>=492;
            status(replace?L"Choose a texture":scene.pictures.contains(sources[k])?L"Replace picture":L"Deep Texture Editor");
            if(click){
                if(replace){if(chooseTexture(k))rebuild();}
                else editTray(k);
            }
            return true;
        }
        if(x<296||x>397)return false;
        Id* id=nullptr;
        for(int i=0;i<5;i++)if(std::abs(y-well[i])<9)id=&s.colorSource[i];
        for(int i:order)if(visible(i)&&linked(i)&&std::abs(y-row[i])<9)id=&s.source[i];
        if(!id)return false;
        if(x<316){
            if(!*id)return false;
            status(L"Return to constant value");
            if(click){*id=0;rebuild();}return true;
        }
        if(x<322)return false;
        int k=(x-322)/19;
        bool remove=*id&&*id==sources[k];
        status(remove?L"Unlink this texture":sources[k]?L"Link this texture":L"Choose a texture");
        if(click){
            if(!sources[k]&&!chooseTexture(k,id==&s.colorSource[0]))return true;
            if(scene.pictures.contains(sources[k])&&(id!=&s.colorSource[0]||s.volume)){
                status(L"Picture maps use Diffuse color");return true;
            }
            *id=remove?0:sources[k];rebuild();
        }
        return true;
    }
    MaterialLab(Scene& s,const fs::path& dir,std::optional<MaterialClip>& clip)
        :Panel(s,dir/"materialcomposer.dat",640,510),clipboard(clip),data(dir){
        if(!s.flat()||!s.findMaterial(s.active().material))
            throw std::runtime_error("Materials Lab requires a supported BR7 surface.");
        assign(*s.findMaterial(s.active().material));
        draw(6,0,0);draw(7,0,40);draw(12,447,39);draw(11,0,443);
        // Extend the tray texture into the gap above the time strip.
        for(int y=443;y<466;++y)for(int x=448;x<632;++x){
            auto& dst=base.pixels[y*width+x];
            if((dst&0xffffff)==0)dst=base.pixels[(884-y)*width+x];
        }
        back=base;
    }
    static double low(int i){return i==S::Refract?1.:(i==S::Bump||i==S::Displacement)?-100.:0.;}
    static double high(int i){return i==S::Refract||i==S::Fuzzy?300.:100.;}
    static COLORREF swatch(Id rgb){return RGB(rgb>>16,(rgb>>8)&255,rgb&255);}
    void field(int i){
        wchar_t num[32];
        swprintf_s(num,L"%.1f",double(work.surface.level[i])*100);
        updating=true;
        SetDlgItemTextW(window,firstField+i,num);
        updating=false;
    }
    void init()override{
        SetWindowTextW(window,L"Materials Lab");
        for(int i:order){
            auto control=CreateWindowExW(0,L"EDIT",L"",WS_CHILD|WS_VISIBLE|WS_TABSTOP|ES_RIGHT|ES_AUTOHSCROLL,
                170,row[i]-7,30,13,window,reinterpret_cast<HMENU>(INT_PTR(firstField+i)),GetModuleHandleW(nullptr),nullptr);
            if(!control)throw std::runtime_error("Cannot create material value field");
            SendMessageW(control,WM_SETFONT,reinterpret_cast<WPARAM>(font),FALSE);
            SendMessageW(control,EM_SETLIMITTEXT,9,0);
        }
        refresh();
        SetFocus(window);
    }
    bool autoFocus()const override{return false;}
    void refresh(){
        pending.fill(false);
        for(int i:order){
            ShowWindow(GetDlgItem(window,firstField+i),visible(i)?SW_SHOWNA:SW_HIDE);
            field(i);
        }
        rebuild();
    }
    bool read(int i,bool strict){
        wchar_t buf[32];GetDlgItemTextW(window,firstField+i,buf,32);
        wchar_t* end=nullptr;double v=std::wcstod(buf,&end);
        if(end==buf||*end||!std::isfinite(v)||v<low(i)||v>high(i)){
            if(strict){
                auto control=GetDlgItem(window,firstField+i);
                SetFocus(control);SendMessageW(control,EM_SETSEL,0,-1);
                throw std::runtime_error("Enter 0 to 100 for a value, -100 to 100 for height or displacement, 0 to 300 for Fuzzy Factor, or 1 to 300 for refraction.");
            }
            return false;
        }
        work.surface.level[i]=float(v/100.);
        return true;
    }
    std::array<bool,S::Count> pending{};
    void commitFields(){
        for(int i:order)if(visible(i)&&pending[i]){read(i,true);field(i);pending[i]=false;}
    }
    void command(int id,int event)override{
        int i=id-firstField;
        if(i<0||i>=S::Count||updating)return;
        if(event==EN_SETFOCUS)status(labels[i]);
        if(event==EN_CHANGE){
            pending[i]=true;
            if(read(i,false))rebuild();
        }
    }
    INT_PTR controlColor(HDC dc)override{
        SetTextColor(dc,RGB(244,244,244));SetBkColor(dc,RGB(34,36,36));
        SetDCBrushColor(dc,RGB(34,36,36));
        return reinterpret_cast<INT_PTR>(GetStockObject(DC_BRUSH));
    }
    void accept()override{
        commitFields();
        scene.setSurface(work.id,work.surface,work.name,edits);
    }
    void status(std::wstring label){
        if(hint==label)return;
        hint=std::move(label);
        RECT r{450,13,630,37};InvalidateRect(window,&r,FALSE);
    }
    // Local approximation of the default blue sky / grey plane test scene.
    // Supersample the silhouette, cast shadow and specular lobe at 2x2.
    void sphere(const S& s){
        if(s.volume){
            base.draw(Viewport::volumeBall(s,lookup(s.source[S::Density],compare),lookup(s.colorSource[0],compare),hardware),40,72);
            return;
        }
        std::optional<sample::Shader> paint;
        if(auto t=lookup(s.colorSource[0],compare))paint.emplace(*t);
        auto img=scene.pictures.find(s.colorSource[0]);
        auto sat=[](double v){return std::clamp(v,0.,1.);};
        double d=sat(s.level[S::Diffuse]),a=sat(s.level[S::Ambient]),spec=sat(s.level[S::Specular]);
        double t=sat(s.level[S::Transparent]),m=sat(s.level[S::Metal]),refl=sat(s.level[S::Reflect]);
        double ior=std::clamp(double(s.level[S::Refract]),.01,3.),stretch=sat(s.level[S::Anisotropy]);
        auto env=[](double y,int c){
            constexpr double sky[]={.045,.16,.72};
            return y>=0?sky[c]+.055*std::min(y,1.):.455;
        };
        for(int py=0;py<96;py++)for(int px=0;px<96;px++){
            double total[3]{};
            for(double u:{.25,.75})for(double v:{.25,.75}){
                double x=(px+u-48)/31.5,y=(49-py-v)/31.5,r=x*x+y*y;
                if(r>=1){
                    double xx=x+.47,yy=y+.87;
                    bool shadow=xx*xx+yy*yy*14<.98;
                    for(int c=0;c<3;c++)total[c]+=shadow?.10+.3*t:env(y-.03,c);
                    continue;
                }
                double z=std::sqrt(1-r),diffuse=std::max(0.,x*.53+y*.69+z*.49);
                double hx=((x-.308)*.53-(y-.4)*.848)/(1+stretch*3.5);
                double hy=((x-.308)*.848+(y-.4)*.53)*(1+2*stretch);
                double lobe=hx*hx+hy*hy,shine=std::exp(-lobe*170),halo=std::exp(-lobe*19);
                double grazing=std::pow(1-z,5),mirror=refl+(1.-refl)*grazing*(t+m)*.7;
                double eta=std::asin(std::sqrt(r))-std::asin(std::min(1.,std::sqrt(r)/ior));
                double rayY=(1-2*std::sin(eta)*std::sin(eta))*y-std::sin(2*eta)*y/std::sqrt(r+1e-9)*3;
                auto bodyColor=paint?paint->get(-1,x*.5,y*.5,z*.5).color:s.color[0];
                if(img!=scene.pictures.end()){
                    auto& pic=img->second;
                    int ix=std::clamp(int((x+1.)*.5*pic.width),0,pic.width-1);
                    int iy=std::clamp(int((1.-y)*.5*pic.height),0,pic.height-1);
                    Id rgb=pic.pixels[iy*pic.width+ix];
                    for(int c=0;c<3;c++)bodyColor[c]=float((rgb>>(16-c*8))&255)/255.f;
                }
                for(int c=0;c<3;c++){
                    double body=bodyColor[c],tint=1-m+m*body;
                    double pigment=body*d*(.075+1.02*diffuse)+a*s.color[1][c];
                    double highlight=spec*tint*(s.color[2][c]*shine+s.color[3][c]*halo*.35);
                    double through=env(rayY,c)*s.color[4][c];
                    total[c]+=sat(pigment*(1-t)*(1-mirror*.42)+highlight+through*t*(1-mirror)
                                +env(2*y*z,c)*mirror*tint);
                }
            }
            Id pixel=255;
            for(double c:total)pixel=(pixel<<8)|Id(sat(c*.25)*255+.5);
            base.pixels[(72+py)*width+40+px]=pixel;
        }
    }
    void dot(int x,int y,Id rgb){
        Image tinted=art.at(449);
        for(auto& v:tinted.pixels){
            Id p=v&0xff000000;
            for(int k:{0,8,16})p|=((((v>>k)&255)*((rgb>>k)&255)+127)/255)<<k;
            v=p;
        }
        base.draw(tinted,x-tinted.width/2,y-tinted.height/2);
    }
    void marker(int y,Id source,bool color){
        if(!source){
            if(!color)draw(450,297,y-7);
            return;
        }
        auto it=std::find(sources.begin(),sources.end(),source);
        int n=int(it-sources.begin());
        if(n<4)draw(451+n,324+19*n,y-7);
    }
    void rebuild(){
        base=back;
        auto& s=work.surface;
        draw(s.volume?600:500,150,235);
        draw(s.volume?22:20,186,130);
        if(s.volume)draw(23,175,112);
        sphere(compare?scene.findMaterial(scene.active().material)->surface:s);
        trays();
        for(int i=0;i<6;i++){
            if(!s.colorSource[i])dot(305,well[i],s.rgb(i));
            marker(well[i]-1,s.colorSource[i],true);
        }
        for(int i:order){
            if(!visible(i))continue;
            if(i==S::Anisotropy)dot(304,row[i]+1,0x777223);
            else if(linked(i))marker(row[i],s.source[i],false);
            if(i==S::Quality)draw(601,319+int(75*std::clamp(s.level[i],0.f,1.f)),368);
            const auto& bar=art.at(s.level[i]<0?103:(row[i]<344?100:101));
            double v=std::clamp(std::abs(s.level[i]*100.)/high(i),0.,1.);
            int length=int(12+v*(bar.width-12)+.5);
            Image slice{length,bar.height,std::vector<Id>(size_t(length)*bar.height)};
            for(int j=0;j<bar.height;j++)
                std::copy_n(bar.pixels.data()+j*bar.width,length,slice.pixels.data()+j*length);
            base.draw(slice,167-length,row[i]-9);
        }
        if(window)InvalidateRect(window,nullptr,FALSE);
    }
    void render(HDC dc)override{
        SetTextColor(dc,RGB(193,193,193));
        RECT r{456,15,626,34};
        if(!hint.empty())DrawTextW(dc,hint.c_str(),-1,&r,DT_LEFT|DT_VCENTER|DT_SINGLELINE|DT_NOPREFIX|DT_END_ELLIPSIS);
        else DrawTextA(dc,work.name.c_str(),-1,&r,DT_LEFT|DT_VCENTER|DT_SINGLELINE|DT_NOPREFIX|DT_END_ELLIPSIS);
        SetTextColor(dc,RGB(137,137,137));text(dc,477,481,85,L"00:00:00.00");
        for(int k=0;k<4;k++)if(sources[k]){
            auto t=lookup(sources[k]);int y=42+k*98;
            SetTextColor(dc,RGB(225,225,225));
            auto picture=scene.pictures.find(sources[k]);
            auto label=std::string(1,char('A'+k))+"   "+(t?t->name():picture!=scene.pictures.end()?picture->second.name:std::string("Unsupported"));
            TexturePanel::caption(dc,495,y+5,113,label.c_str());
            text(dc,499,y+73,109,t?L"Deep Texture Editor":picture!=scene.pictures.end()?L"Picture":L"Read only");
        }
    }
    void chooseColor(int i){
        auto& s=work.surface;
        if(s.colorSource[i]){status(L"Linked texture preserved");return;}
        static COLORREF wells[16]{};
        for(int j=0;j<6;j++)wells[j]=swatch(s.rgb(j));
        CHOOSECOLORW c{sizeof(c)};
        c.hwndOwner=window;c.rgbResult=wells[i];c.lpCustColors=wells;c.Flags=CC_FULLOPEN|CC_RGBINIT;
        if(ChooseColorW(&c)){
            s.color[i]={GetRValue(c.rgbResult)/255.f,GetGValue(c.rgbResult)/255.f,GetBValue(c.rgbResult)/255.f};
            rebuild();
        }
    }
    void choosePreset(){
        HMENU menu=CreatePopupMenu();
        HMENU volumes=CreatePopupMenu(),slabs=CreatePopupMenu();
        AppendMenuW(menu,MF_POPUP,UINT_PTR(slabs),L"Slab clouds");
        AppendMenuW(menu,MF_POPUP,UINT_PTR(volumes),L"Clouds and smoke");
        AppendMenuW(menu,MF_SEPARATOR,0,nullptr);
        for(size_t i=0;i<scene.materials.size();++i){
            auto& item=scene.materials[i];
            auto group=item.surface.volume?(item.name.find("Slab")!=std::string::npos?slabs:volumes):menu;
            AppendMenuA(group,item.id==work.id?MF_CHECKED:0,i+1,item.name.c_str());
        }
        POINT p{138,89};ClientToScreen(window,&p);
        int item=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_NONOTIFY,p.x,p.y,0,window,nullptr);
        DestroyMenu(menu);
        if(item){assign(scene.materials.at(item-1));refresh();status(L"");}
    }
    void randomize(){
        auto unit=[](){return float(std::rand())/float(RAND_MAX);};
        auto& s=work.surface;
        for(int i=0;i<3;i++)if(!s.colorSource[i])s.color[i]={unit(),unit(),unit()};
        s.level[S::Diffuse]=.55f+unit()*.45f;s.level[S::Specular]=unit();
        s.level[S::Metal]=unit();s.level[S::Reflect]=unit()*.45f;
        refresh();
    }
    void moveSlider(int x){
        int i=held;
        double scale=GetKeyState(VK_SHIFT)<0?.1:1.;
        double v=qualityTrack?(x-320)*100./75.:std::round((startValue+scale*(startX-x)*high(i)/59.)*10.)/10.;
        work.surface.level[i]=float(std::clamp(v,low(i),high(i))/100.);
        pending[i]=false;field(i);rebuild();
    }
    void input(UINT msg,int x,int y,WPARAM)override{
        if(msg==WM_CAPTURECHANGED||msg==WM_LBUTTONUP){
            held=-1;qualityTrack=false;
            if(compare){compare=false;rebuild();}
            if(GetCapture()==window)ReleaseCapture();
            return;
        }
        if(msg!=WM_LBUTTONDOWN&&msg!=WM_MOUSEMOVE)return;
        if(held>=0){if(qualityTrack||x!=startX||work.surface.level[held]!=float(startValue/100.))moveSlider(x);return;}
        if(compare)return;
        bool click=msg==WM_LBUTTONDOWN;
        auto hit=[&](int l,int t,int r,int b){return x>=l&&x<=r&&y>=t&&y<=b;};
        if(hit(571,480,597,500)){status(L"Cancel");if(click)close(false);return;}
        if(hit(600,480,628,500)){status(L"Apply Material");if(click)close(true);return;}
        if(hit(142,212,159,236)){
            status(L"Restore original material");
            if(click){assign(*scene.findMaterial(scene.active().material));refresh();}
            return;
        }
        if(click){commitFields();SetFocus(window);}
        if(hit(186,130,222,166)||hit(175,112,234,126)){
            status(work.surface.volume?L"Switch to Surface":L"Switch to Volume");
            if(click){
                auto& s=work.surface;
                s.volume=!s.volume;
                if(s.volume&&!s.source[S::Density]&&s.level[S::Density]==0.f){
                    s.level[S::Density]=.45f;
                    s.level[S::Edge]=.55f;
                    s.level[S::Fuzzy]=1.f;
                    s.level[S::Quality]=.55f;
                }
                assign(work,edits);refresh();
            }
            return;
        }
        if(hit(40,72,135,167)){
            status(L"Hold to compare original");
            if(click){compare=true;SetCapture(window);rebuild();}
            return;
        }
        if(hit(36,169,71,187)){status(L"Copy Material");if(click){clipboard=MaterialClip{work,edits};status(L"Material copied");}return;}
        if(hit(75,169,112,187)){
            status(clipboard?L"Paste Material":L"No material copied");
            if(click&&clipboard){assign(clipboard->finish,clipboard->edits);refresh();}
            return;
        }
        if(hit(136,72,150,93)||hit(118,169,139,187)||hit(449,12,631,36)){
            status(L"Choose a material");if(click)choosePreset();return;
        }
        if(hit(142,173,159,198)){status(L"Randomize finish");if(click)randomize();return;}
        if(work.surface.volume&&hit(318,row[S::Quality]-8,398,row[S::Quality]+8)){
            status(L"Quality / Speed");
            if(click){
                held=S::Quality;qualityTrack=true;
                SetCapture(window);moveSlider(x);
            }
            return;
        }
        if(grid(x,y,click))return;
        for(int i=0;i<6;i++)if(hit(217,well[i]-8,315,well[i]+8)){
            status(work.surface.colorSource[i]?L"Linked texture preserved":colors[i]);if(click)chooseColor(i);
            return;
        }
        for(int i:order)if(visible(i)&&hit(105,row[i]-8,295,row[i]+8)){
            status(labels[i]);
            if(click){
                if(x<168){
                    held=i;startX=x;startValue=work.surface.level[i]*100.;
                    double edge=155.-47.*std::clamp(std::abs(startValue/high(i)),0.,1.);
                    SetCapture(window);
                    if(x<edge-1){
                        startValue=(155.-x)*high(i)/47.;
                        moveSlider(x);
                    }
                }
                else{
                    HWND ctl=GetDlgItem(window,firstField+i);
                    SetFocus(ctl);SendMessageW(ctl,EM_SETSEL,0,-1);
                }
            }
            return;
        }
        status(L"");
    }
};
