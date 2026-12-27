// Standalone development shell for the SampleLib Browser component.
//   --size WxH          initial window size (default 1120x720)
//   --snapshot FILE     render the browser to a PNG after --delay ms, then quit
//   --delay MS          wait before the snapshot (default 2500, lets the CLI answer)
//   --page NAME         start on browse, instruments, kits or jam
//   --query TEXT        search for TEXT first
//   --then ACTION       suggest (a random kit) or generate (a jam) once the window is up; similar, slice or map
//                       the first search result; vary the kit's pads
//   --side NAME         Kits sidebar: samples, folders or unplaced
//   --type TEXT         type TEXT into the search box once the catalogue has answered
#include "Browser.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace {
juce::String arg(const juce::StringArray& a,const char* name,const juce::String& fallback={}){
    const int i=a.indexOf(name);return i>=0&&i+1<a.size()?a[i+1]:fallback;
}
class Window final : public juce::DocumentWindow {
public:
    Window(sl::Host& host,int w,int h):DocumentWindow("SampleLib Preview",juce::Colour(0xff111316),DocumentWindow::allButtons,true),
        browser(host,[this]{docked=!docked;browser.setDocked(docked);}){
        setUsingNativeTitleBar(true);setResizable(true,false);setResizeLimits(320,300,2400,1600);
        setContentNonOwned(&browser,true);centreWithSize(w,h);setVisible(true);browser.setDocked(docked);
    }
    void closeButtonPressed() override {juce::JUCEApplication::getInstance()->systemRequestedQuit();}
    sl::Browser browser;
    bool docked=false;
};
class App final : public juce::JUCEApplication, private juce::Timer {
public:
    const juce::String getApplicationName() override {return "SampleLib Preview";}
    const juce::String getApplicationVersion() override {return "0.1";}
    bool moreThanOneInstanceAllowed() override {return true;}
    void initialise(const juce::String&) override {
        const auto args=getCommandLineParameterArray();
        const auto size=juce::StringArray::fromTokens(arg(args,"--size","1120x720"),"x","");
        host=std::make_unique<sl::Host>();
        window=std::make_unique<Window>(*host,size[0].getIntValue(),size[1].getIntValue());
        const auto page=arg(args,"--page");
        if(page=="instruments")window->browser.showPage(sl::Browser::Page::instruments);
        if(page=="kits")window->browser.showPage(sl::Browser::Page::kits);
        if(page=="jam")window->browser.showPage(sl::Browser::Page::jam);
        if(page=="slice")window->browser.showPage(sl::Browser::Page::slice);
        if(args.contains("--query"))window->browser.search(arg(args,"--query"));
        const auto then=arg(args,"--then");
        if(then=="suggest")window->browser.suggestKit();
        if(then=="generate")window->browser.generateJam();
        // Once the search has answered: act on its first result.
        if(then=="vary")window->browser.suggestKit();
        if(then=="similar"||then=="slice"||then=="vary"||then=="map")
            juce::Timer::callAfterDelay(then=="vary"?3000:1500,[this,then]{if(window)window->browser.actOnFirst(then);});
        if(args.contains("--side"))window->browser.showKitSide(arg(args,"--side"));
        if(args.contains("--type"))juce::Timer::callAfterDelay(1200,[this,text=arg(args,"--type")]{if(window)window->browser.typeInSearch(text);});
        // A second page shown later, to check nothing from the first stays behind.
        if(args.contains("--after"))juce::Timer::callAfterDelay(1000,[this,next=arg(args,"--after")]{
            if(!window)return;
            using P=sl::Browser::Page;
            window->browser.showPage(next=="instruments"?P::instruments:next=="kits"?P::kits:next=="jam"?P::jam:next=="slice"?P::slice:P::browse);});
        snapshot=arg(args,"--snapshot");
        if(snapshot.isNotEmpty())startTimer(arg(args,"--delay","2500").getIntValue());
    }
    void shutdown() override {window.reset();host.reset();}
private:
    void timerCallback() override {
        stopTimer();
        auto& b=window->browser;
        auto image=b.createComponentSnapshot(b.getLocalBounds(),true,2.0f);
        juce::File out=juce::File::getCurrentWorkingDirectory().getChildFile(snapshot);
        out.deleteFile();
        juce::FileOutputStream stream(out);
        if(stream.openedOk())juce::PNGImageFormat().writeImageToStream(image,stream);
        stream.flush();
        std::fprintf(stderr,"snapshot: %s\n",out.getFullPathName().toRawUTF8());
        quit();
    }
    std::unique_ptr<sl::Host> host;
    std::unique_ptr<Window> window;
    juce::String snapshot;
};
}
START_JUCE_APPLICATION(App)
