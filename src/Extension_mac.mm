// Native REAPER extension, not a VST/AU. All host mutations run on the UI thread.
#import <Cocoa/Cocoa.h>
#import <objc/message.h>
#define REAPERAPI_IMPLEMENT
#include "ReaperApi.h"
#include "Browser.h"
#include "WDL/swell/swell-dlggen.h"

namespace {
reaper_plugin_info_t* info=nullptr;
int actionId=0;
gaccel_register_t action{};
constexpr auto windowId="SampleLibBrowser";
using GetSwell=void*(*)(const char*);
using CreateDialogFn=HWND(*)(SWELL_DialogResourceIndex*,const char*,HWND,DLGPROC,LPARAM);
using DestroyFn=void(*)(HWND);
using ShowFn=void(*)(HWND,int);

GetSwell swellProvider(){
    id delegate=[NSApp delegate];
    SEL selector=@selector(swellGetAPPAPIFunc);
    if(!delegate||![delegate respondsToSelector:selector])return nullptr;
    using Getter=void*(*)(id,SEL);
    auto get=reinterpret_cast<Getter>([delegate methodForSelector:selector]);
    auto api=reinterpret_cast<GetSwell>(get(delegate,selector));
    return api&&api(nullptr)==reinterpret_cast<void*>(0x100)?api:nullptr;
}
class ExtensionWindow;
ExtensionWindow* callbackWindow=nullptr;

class FloatingWindow final : public juce::DocumentWindow {
public:
    FloatingWindow():DocumentWindow("SampleLib",juce::Colour(0xff191e25),DocumentWindow::closeButton|DocumentWindow::minimiseButton,true){
        setUsingNativeTitleBar(true);setResizable(true,false);setResizeLimits(480,310,2000,1400);
    }
    void closeButtonPressed() override {if(onClose)onClose();setVisible(false);}
    std::function<void()> onClose;
};
class ExtensionWindow final : private juce::AsyncUpdater {
public:
    ExtensionWindow():gui(),host(),browser(host,[this]{triggerAsyncUpdate();}){
        callbackWindow=this;
        wantDock=host.setting("dock")!="0";
        if(auto api=swellProvider()){
            create=reinterpret_cast<CreateDialogFn>(api("SWELL_CreateDialog"));
            destroy=reinterpret_cast<DestroyFn>(api("DestroyWindow"));
            show=reinterpret_cast<ShowFn>(api("ShowWindow"));
        }
    }
    ~ExtensionWindow() override {
        cancelPendingUpdate();browser.stopPreview();closeContainer();callbackWindow=nullptr;
    }
    // Whether keys belong to the browser: its view holds the window's keyboard focus.
    bool hasKeyboard(){
        auto* peer=browser.getPeer();
        return browser.isShowing()&&peer&&peer->isFocused();
    }
    void open(){
        if(hwnd){show(hwnd,SW_SHOW);if(isDocked)DockWindowActivate(hwnd);return;}
        if(floating){floating->setVisible(true);floating->toFront(true);return;}
        if(create&&destroy&&show){
            // Real SWELL dialog (host-compatible HWND) with an embedded JUCE NSView.
            // Do not pass a JUCE top-level native peer directly to DockWindowAddEx.
            static SWELL_DialogResourceIndex resource{MAKEINTRESOURCE(4101),"SampleLib",
                SWELL_DLG_WS_RESIZABLE|SWELL_DLG_WS_OPAQUE|SWELL_DLG_WS_NOAUTOSIZE,[](HWND,int){},850,570,nullptr};
            hwnd=create(&resource,resource.resid,GetMainHwnd(),dialogProc,0);
            if(hwnd){
                id object=reinterpret_cast<id>(hwnd);
                if([object isKindOfClass:[NSView class]]){
                    NSView* view=(NSView*)object;
                    browser.setBounds(0,0,(int)view.bounds.size.width,(int)view.bounds.size.height);
                    browser.addToDesktop(0,reinterpret_cast<void*>(view));
                    browser.setVisible(true);show(hwnd,SW_SHOW);
                    if(wantDock){
                        DockWindowAddEx(hwnd,"SampleLib",windowId,true);
                        bool floatingDocker=false;
                        isDocked=DockIsChildOfDock(hwnd,&floatingDocker)>=0;
                        if(isDocked)DockWindowActivate(hwnd);
                    }
                    browser.setDocked(isDocked);resize();return;
                }
                destroy(hwnd);hwnd=nullptr;
            }
        }
        // SWELL provider or child handle unavailable: standalone JUCE window.
        // No app/message loop is started; REAPER owns the host event loop.
        floating=std::make_unique<FloatingWindow>();
        floating->setContentNonOwned(&browser,true);
        floating->centreWithSize(850,570);
        floating->onClose=[this]{browser.stopPreview();};
        floating->setVisible(true);browser.setVisible(true);browser.setDocked(false);
    }
    INT_PTR message(HWND handle,UINT msg,WPARAM wParam,LPARAM){
        if(msg==WM_SIZE&&handle==hwnd){resize();return 1;}
        if(msg==WM_SHOWWINDOW&&handle==hwnd&&!wParam)browser.stopPreview();
        if(msg==WM_CLOSE&&handle==hwnd){
            browser.stopPreview();
            if(isDocked)closeContainer();
            else show(hwnd,SW_HIDE);
            return 1;
        }
        if(msg==WM_DESTROY&&handle==hwnd){
            browser.stopPreview();
            if(browser.isOnDesktop())browser.removeFromDesktop();
            hwnd=nullptr;isDocked=false;return 0;
        }
        return 0;
    }
private:
    juce::ScopedJuceInitialiser_GUI gui; // Must outlive all JUCE components.
    sl::Host host;
    sl::Browser browser;
    HWND hwnd=nullptr;
    CreateDialogFn create=nullptr;
    DestroyFn destroy=nullptr;
    ShowFn show=nullptr;
    std::unique_ptr<FloatingWindow> floating;
    bool wantDock=true,isDocked=false;
    static INT_PTR dialogProc(HWND h,UINT msg,WPARAM w,LPARAM l){
        return callbackWindow?callbackWindow->message(h,msg,w,l):0;
    }
    void resize(){
        if(!hwnd)return;
        id obj=reinterpret_cast<id>(hwnd);
        if([obj isKindOfClass:[NSView class]]){
            NSView* v=(NSView*)obj;const auto b=v.bounds;
            browser.setBounds(0,0,(int)b.size.width,(int)b.size.height);
        }
    }
    void closeContainer(){
        if(floating){floating->clearContentComponent();floating.reset();}
        if(hwnd){
            if(browser.isOnDesktop())browser.removeFromDesktop();
            if(isDocked){
                isDocked=false;
                DockWindowRemove(hwnd);
            }
            if(hwnd&&destroy){auto old=hwnd;destroy(old);hwnd=nullptr;}
        }
        isDocked=false;
    }
    void handleAsyncUpdate() override {
        wantDock=!isDocked;
        host.setting("dock",wantDock?"1":"0");
        browser.stopPreview();closeContainer();open();
    }
};
std::unique_ptr<ExtensionWindow> window;
// Docked windows otherwise lose typed keys to REAPER's main shortcuts (Delete removes tracks).
int translateAccel(MSG*,accelerator_register_t*){
    return window&&window->hasKeyboard()?-10:0;  // -10 (macOS): ours, deliver the raw event to the focused view
}
accelerator_register_t keys{translateAccel,true,nullptr};
bool actionHook(int command,int){
    if(command!=actionId)return false;
    try{if(!window)window=std::make_unique<ExtensionWindow>();window->open();}
    catch(const std::exception& e){if(ShowConsoleMsg){std::string message="SampleLib: "+std::string(e.what())+"\n";ShowConsoleMsg(message.c_str());}}
    return true;
}
}
extern "C" REAPER_PLUGIN_DLL_EXPORT int REAPER_PLUGIN_ENTRYPOINT(REAPER_PLUGIN_HINSTANCE, reaper_plugin_info_t* rec){
    if(!rec){
        if(info){info->Register("-accelerator",&keys);info->Register("-hookcommand",reinterpret_cast<void*>(actionHook));info->Register("-gaccel",&action);}
        window.reset();info=nullptr;return 0;
    }
    if(rec->caller_version!=REAPER_PLUGIN_VERSION||!rec->GetFunc||!rec->Register)return 0;
    if(REAPERAPI_LoadAPI(rec->GetFunc)!=0)return 0;
    info=rec;
    actionId=rec->Register("command_id",(void*)"SAMPLELIB_OPEN_BROWSER");
    if(!actionId){info=nullptr;return 0;}
    action.accel.cmd=static_cast<WORD>(actionId);action.desc="SampleLib: Open sample browser";
    if(!rec->Register("gaccel",&action)){info=nullptr;return 0;}
    if(!rec->Register("hookcommand",reinterpret_cast<void*>(actionHook))){
        rec->Register("-gaccel",&action);info=nullptr;return 0;
    }
    rec->Register("accelerator",&keys);
    return 1;
}
