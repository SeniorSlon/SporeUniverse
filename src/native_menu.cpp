#include "native_menu.h"
#include "game_window.h"
#include "native_galaxy.h"
#include "native_save_card.h"
#include <algorithm>
#include <array>
#include <cstring>
#include <cmath>
#include <ostream>
#include <optional>
#include <string>
#include <string_view>
#include <Spore/LocalizedString.h>
#include <Spore/UTFWin/UIRenderer.h>
#include <Spore/UTFWin/IButton.h>
#include <Spore/UTFWin/IDialog.h>
#include <Spore/UTFWin/Image.h>
#include <Spore/UTFWin/ITextEdit.h>
#include <Spore/UTFWin/IWindowManager.h>
#include <Spore/UTFWin/IWinProc.h>
#include <Spore/UTFWin/Message.h>
#include <Spore/Resource/Paths.h>

namespace native_menu {
namespace {
using namespace UTFWin;

// Original navigation rows in Maxis' GGEZoomPanelV2.spui.
constexpr uint32_t playRow=0x061dd69b;
constexpr uint32_t adventuresRow=0x070d74e7;
constexpr uint32_t galleryAnchor=0x010ed852;
// The permanent Galaxy rail ends at y=259 at the 28-unit reference
// row height. GGE also installs an unpositioned version of the same row
// near its logo, so its rectangle cannot anchor a visible accessory.
constexpr float railLeft=8.f;
constexpr float belowAdventures=267.f;
constexpr float referenceRowHeight=28.f;
constexpr uint32_t buttonIDs[]={
    id("LivingPlanetStageButton"),id("LivingPlanetNewGame"),
    id("LivingPlanetContinue"),id("LivingPlanetLegacy")
};
IWindowPtr host,play,adventures;
// Stage controls in Galactic Adventures' GGENewGameFlowUIv1-EP1.
constexpr uint32_t spaceStage=0x053f0707,civStage=0x053f06fc;
constexpr int stageWheelRow=4;
constexpr uint32_t expandedSaveStage=0x0594a640, expandedSaveName=0x02e712e4;
constexpr const char16_t* universeLoadingCaption=u"Этап «Вселенная»";
IWindowPtr wheelSpace,wheelButton,wheelLabel,wheelPreview,wheelPrompt;
IWindowPtr wheelIllustration;
IDrawablePtr stockWheelIllustration;
int stockIllustrationShade=0;
bool stockIllustrationVisible=false;
bool universeIconHovered=false;
void restoreWheelPreview(){
    if(wheelIllustration){
        wheelIllustration->SetDrawable(stockWheelIllustration.get());
        wheelIllustration->SetShadeColor(Math::Color(stockIllustrationShade));
        wheelIllustration->SetVisible(stockIllustrationVisible ||
            (wheelSpace && (wheelSpace->GetState()&kStateHover)));
        wheelIllustration=nullptr;
        stockWheelIllustration=nullptr;
    }
    if(wheelPrompt)wheelPrompt->SetVisible(!wheelSpace || !(wheelSpace->GetState()&kStateHover));
    wheelPrompt=nullptr;
    if(wheelPreview)wheelPreview->SetVisible(false);
}
void clearWheel(){
    restoreWheelPreview();
    universeIconHovered=false;
    for(auto* slot:{&wheelPreview,&wheelLabel,&wheelButton}){
        if(*slot && (*slot)->GetParent())(*slot)->GetParent()->RemoveWindow(slot->get());
        *slot=nullptr;
    }
    wheelSpace=nullptr;
}
std::array<IWindowPtr,4> buttons;
bool expanded=false, toggleRequested=false, canContinue=false, canLegacy=false;
Entry pending=Entry::None;
int pressedRow=-1;

int index(Entry entry){return static_cast<int>(entry);}
Math::Point midpoint(const Math::Rectangle& rect){
    return {(rect.x1+rect.x2)*.5f,(rect.y1+rect.y2)*.5f};
}
bool contains(const Math::Rectangle& rect, Math::Point p){
    return p.x>=rect.x1 && p.x<rect.x2 && p.y>=rect.y1 && p.y<rect.y2;
}
bool inBranch(IWindow* parent,IWindow* child){
    return child && (child==parent || parent->IsAncestorOf(child));
}
bool visible(IWindow* window){
    if(!window)return false;
    for(auto* p=window;p;p=p->GetParent())if(!p->IsVisible())return false;
    const auto& area=window->GetRealArea();
    return area.GetWidth()>0 && area.GetHeight()>0;
}
IWindow* mainWindow(){
    auto* manager=IWindowManager::Get();
    return manager?manager->GetMainWindow():nullptr;
}
float rowHeight(IWindow& row) {
    return std::clamp(row.GetRealArea().GetHeight(),24.f,62.f);
}
IWindow* windowAt(Math::Point point){
    auto* manager=IWindowManager::Get();
    return manager?manager->GetWindowAtPosition(point):nullptr;
}
bool hitStockRow(IWindow* row) {
    if(!visible(row) || !row->IsEnabled())return false;
    const auto area=row->GetRealArea();
    const Math::Point sample{area.x1+std::min(38.f,area.GetWidth()*.35f),midpoint(area).y};
    return inBranch(row,windowAt(sample));
}

struct Search {
    uint32_t id;
    IWindow* candidate=nullptr;
    bool interactive=false;
};
bool findVisibleRow(IWindow* window,void* data) {
    auto& search=*static_cast<Search*>(data);
    if(window->GetControlID()!=search.id || !visible(window))return true;
    const bool interactive=hitStockRow(window);
    if(!search.candidate || (interactive && !search.interactive)){
        search.candidate=window;search.interactive=interactive;
    }
    return true;
}
IWindow* galleryRow(IWindow* root,uint32_t id){
    Search search{id};
    IWindow::ExecuteHierarchy(root,findVisibleRow,&search);
    return search.candidate;
}
bool checkDialog(IWindow* window,void* data) {
    bool& present=*static_cast<bool*>(data);
    if(present || !visible(window) || window->IsIgnoringMouse())return true;
    const char* component=window->GetComponentName();
    if(!object_cast<IDialog>(window) && (!component || std::strcmp(component,"WinDialog")!=0))return true;
    present=inBranch(window,windowAt(midpoint(window->GetRealArea())));
    return true;
}
bool modalOpen(){
    auto* root=mainWindow();
    bool open=false;
    if(root)IWindow::ExecuteHierarchy(root,checkDialog,&open);
    return open;
}
bool allowed(int row){
    switch(static_cast<Entry>(row)){
    case Entry::None: return true;
    case Entry::NewGame: return true;
    case Entry::Continue: return canContinue;
    case Entry::Legacy: return canLegacy;
    case Entry::SolarStage: return false;
    }
    return false;
}
bool queue(int row) {
    if(row==0){
        toggleRequested=true;
    }else if(allowed(row)){
        pending=static_cast<Entry>(row);
    }else return false;
    return true;
}
bool onMessage(IWindow*, const Message& message) {
    if(!message.IsType(kMsgButtonClick))return false;
    if(wheelButton && (message.IsSource(wheelButton.get()) || message.IsSource(wheelLabel.get()))){
        pending=Entry::SolarStage;return true;
    }
    if(!available() || modalOpen())return false;
    for(int row=0;row<int(buttons.size());++row)
        if(message.IsSource(buttons[row].get()) && visible(buttons[row].get()))return queue(row);
    return false;
}
constexpr const char16_t* universeName(){return u"Вселенная";}
IWindowPtr makeButton(IWindow& parent,IWindow& style,uint32_t control,const char16_t* caption) {
    auto* source=object_cast<IButton>(&style);
    IButtonPtr button=IButton::Create();
    if(!button || !source)return {};
    IWindowPtr land=button->ToWindow();
    land->SetControlID(control);
    land->SetCommandID(control);
    land->SetCaption(caption);
    land->SetTextFontID(0xaf14b67e);
    land->SetCursorID(style.GetCursorID());
    if(auto* drawable=source->GetButtonDrawable())button->SetButtonDrawable(drawable);
    else land->SetDrawable(style.GetDrawable());
    button->SetTextOutline(source->GetTextOutline());
    for(int state=0;state<8;++state){
        const auto styleState=StateIndices(state);
        button->SetCaptionColor(styleState,source->GetCaptionColor(styleState));
    }
    land->SetEnabled(true);
    land->SetIgnoreMouse(false);
    land->SetVisible(false);
    land->AddWinProc(onMessage,kEventFlagBasicInput);
    parent.AddWindow(land.get());
    parent.BringToFront(land.get());
    return land;
}
class LivingPlanetIcon final:public DefaultDrawable {
    bool* renderedHover;
public:
    static void oval(Graphics2D& g,Math::Point center,float rx,float ry,float angle,
                     Math::Color top,Math::Color bottom){
        const float ca=std::cos(angle),sa=std::sin(angle);
        const float a=ca*ca/(rx*rx)+sa*sa/(ry*ry);
        const float b=ca*sa*(1.f/(rx*rx)-1.f/(ry*ry));
        const float extent=std::hypot(rx*sa,ry*ca);
        const int rows=std::max(2,int(std::ceil(2.f*extent)));
        const float height=2.f*extent/rows;
        for(int row=0;row<rows;++row){
            const float f=(row+.5f)/rows;
            const float y=(2.f*f-1.f)*extent;
            const float shift=-b*y/a;
            const float half=std::sqrt(std::max(0.f,1.f-y*y/(extent*extent))/a);
            const auto channel=[f](uint8_t first,uint8_t second){return uint8_t(first+(second-first)*f+.5f);};
            const auto red=channel(top.r,bottom.r),green=channel(top.g,bottom.g),blue=channel(top.b,bottom.b);
            const auto alpha=channel(top.a,bottom.a);
            const float left=center.x+shift-half,right=center.x+shift+half,upper=center.y-extent+row*height;
            const float feather=std::min(.64f,half*.5f);
            g.SetColor(Math::Color(red,green,blue,alpha));
            g.FillRectangle(left+feather,upper,right-feather,upper+height);
            g.SetColor(Math::Color(red,green,blue,uint8_t(alpha*.48f)));
            g.FillRectangle(left-feather*.45f,upper,left+feather,upper+height);
            g.FillRectangle(right-feather,upper,right+feather*.45f,upper+height);
        }
    }
    explicit LivingPlanetIcon(bool* hover=nullptr):renderedHover(hover){mnRefCount=0;}
    void Paint(UIRenderer* renderer,const Math::Rectangle& area,const RenderParams& params) override {
        const float size=std::min(area.GetWidth(),area.GetHeight());
        if(size<2.f)return;
        auto& g=renderer->GetGraphics2D();
        const float x=area.x1+.5f*size,y=area.y1+.5f*size;
        const auto draw=[&](float dx,float dy,float rx,float ry,float angle,uint32_t top,uint32_t bottom){
            oval(g,{x+dx*size,y+dy*size},rx*size,ry*size,angle,Math::Color(top),Math::Color(bottom));
        };
        const bool pressed=(params.state&kStateClicked)!=0;
        const bool hover=(params.state&kStateHover)!=0;
        if(renderedHover)*renderedHover=hover;
        draw(0,0,.486f,.486f,0,hover?0xffd9eef7:0xffa8c0ce,0xff45adce);
        draw(0,0,.452f,.452f,0,0xff31556e,0xff052c45);
        draw(0,.007f,.424f,.424f,0,hover?0xff406780:0xff264458,0xff046896);
        draw(0,-.231f,.322f,.113f,0,0x7c98b5c5,0x00648096);
        draw(0,.211f,.343f,.143f,0,0x0005a7dc,0x6c008ebf);
        const float drop=pressed?.025f:0.f;
        constexpr float pi=3.14159265f;
        for(int arm=0;arm<2;++arm){
            for(int i=0;i<15;++i){
                const auto angle=float(arm)*pi+float(i)*.234f;
                const float range=.031f+float(i)*.020f;
                const float size=.040f-float(i)*.0012f;
                draw(std::cos(angle)*range,std::sin(angle)*range*.73f+drop,
                    size,size*.78f,angle,0xffc2f2ff,0x2295dcfb);
            }
        }
        draw(0,drop,.092f,.092f,0,0xffe6fcff,0x22a8edff);
        draw(-.20f,-.20f,.029f,.029f,0,0xffa4dafa,0x00266b93);
        draw(.24f,.17f,.024f,.024f,0,0xffacdef9,0x00266b93);
        g.SetColor(Math::Color::WHITE);
    }
};
bool wheelHit(Math::Point p){
    for(auto* button:{wheelButton.get(),wheelLabel.get()}){
        if(!visible(button) || !contains(button->GetRealArea(),p))continue;
        auto* hit=windowAt(p);
        if(inBranch(button,hit))return true;
        if(hit && hit->IsAncestorOf(button) && hitStockRow(wheelSpace.get()))return true;
    }
    return false;
}
class WheelPreviewArt final:public DefaultDrawable {
    ImagePtr ribbon;
public:
    WheelPreviewArt(){
        mnRefCount=0;
        Image::GetImage({id("gge-rollover-panel-top"),Image::kTypePNG,0x02e9a2ca},ribbon);
    }
    void Paint(UIRenderer* renderer,const Math::Rectangle& area,const RenderParams&) override {
        auto& graphics=renderer->GetGraphics2D();
        const float scale=area.GetWidth()/428.f;
        const float split=area.y1+25.f*scale;
        const Math::Rectangle title{area.x1,area.y1,area.x1+318.f*scale,split};
        graphics.SetColor(Math::Color::WHITE);
        if(ribbon)graphics.DrawImageScaled(title,ribbon.get(),ribbon->GetTexCoords());
        else graphics.FillGradientHorizontal(title,Math::Color(0x00202c58),Math::Color(0xaa414b6c));
        graphics.FillGradientHorizontal({area.x1,split,area.x1+360.f*scale,area.y2-4.f*scale},
            Math::Color(0x00162040),Math::Color(0xe3233058));
    }
};
class WheelGalaxyArt final:public DefaultDrawable {
    ImagePtr galaxy;
public:
    explicit WheelGalaxyArt(const ImagePtr& image):galaxy(image){
        mnRefCount=0;
    }
    void Paint(UIRenderer* renderer,const Math::Rectangle& area,const RenderParams&) override {
        const auto center=midpoint(area);
        const float radius=std::min(area.GetWidth(),area.GetHeight())*.419f;
        if(radius<2.f)return;
        auto& graphics=renderer->GetGraphics2D();
        LivingPlanetIcon::oval(graphics,center,radius,radius,0.f,
            Math::Color(0xffacbbd9),Math::Color(0xff426388));
        const float inside=radius*.94f;
        LivingPlanetIcon::oval(graphics,center,inside,inside,0.f,
            Math::Color(0xff101c37),Math::Color(0xff080d25));
        graphics.SetColor(Math::Color::WHITE);
        graphics.DrawImageScaled({center.x-inside,center.y-inside,center.x+inside,center.y+inside},
            galaxy.get(),galaxy->GetTexCoords());
    }
};
void updateWheelPreview(){
    // Use the same Spore hover state that lights the icon during painting.
    const bool hovered=universeIconHovered || (wheelButton->GetState()&kStateHover) ||
        (wheelLabel->GetState()&kStateHover);
    if(!hovered){
        restoreWheelPreview();
        return;
    }
    constexpr uint32_t chooseStagePrompt=0x05b82168;
    constexpr uint32_t spaceStageIllustration=0x05941bb0;
    constexpr uint32_t spaceStagePreview=0x05b218d8;
    auto* parent=wheelSpace->GetParent();
    auto space=wheelSpace->GetArea();
    float scale=space.GetWidth()/58.f;
    Math::Point origin{space.x1-396.f*scale,space.y1-175.f*scale};
    for(auto* ancestor=parent;ancestor;ancestor=ancestor->GetParent()){
        auto* preview=ancestor->FindWindowByID(spaceStagePreview);
        if(!preview || !preview->GetParent())continue;
        parent=preview->GetParent();
        space=preview->GetArea();
        scale=space.GetWidth()/348.f;
        origin={space.x1,space.y1-25.f*scale};
        break;
    }
    if(!parent || scale<=0.f){restoreWheelPreview();return;}
    if(!wheelIllustration && (!wheelPreview || !wheelPreview->IsVisible())){
        for(auto* ancestor=wheelSpace->GetParent();ancestor;ancestor=ancestor->GetParent()){
            auto* illustration=ancestor->FindWindowByID(spaceStageIllustration);
            if(!illustration)continue;
            ImagePtr art;
            Image::GetImage({id("UniverseWheelPreviewArt"),Image::kTypePNG,id("LivingPlanetStage")},art);
            if(!art)break;
            // This window is painted over the stock globe during the Space rollover.
            wheelIllustration=illustration;
            stockWheelIllustration=illustration->GetDrawable();
            stockIllustrationShade=illustration->GetShadeColor();
            stockIllustrationVisible=illustration->IsVisible();
            illustration->SetDrawable(new WheelGalaxyArt(art));
            IWindow::SetOpacity(illustration,1.f);
            break;
        }
    }
    if(wheelIllustration)wheelIllustration->SetVisible(true);
    if(!wheelPreview){
        // Match the native tooltip's anchor in the wheel's coordinate space.
        wheelPreview=IWindow::CreatePanel(parent);
        if(!wheelPreview)return;
        wheelPreview->SetIgnoreMouse(true);
        wheelPreview->SetDrawable(new WheelPreviewArt());
        parent->BringToFront(wheelPreview.get());
        constexpr const char16_t* lines[]={universeName(),u"Исследуй галактики,",
            u"заселяй новые миры и следи",u"за эволюцией жизни от клетки",
            u"до космических цивилизаций."};
        for(unsigned row=0;row<std::size(lines);++row){
            const auto label=makeButton(*wheelPreview,*wheelButton,id("UniverseWheelPreviewTitle")+row,lines[row]);
            if(!label)continue;
            auto* text=object_cast<IButton>(label.get());
            text->SetButtonDrawable(nullptr);
            label->SetDrawable(nullptr);
            label->SetTextFontID(row?0x6948d3f6:0x02eed114);
            for(int state=0;state<8;++state)
                text->SetCaptionColor(StateIndices(state),Math::Color(row?0xfff4faff:0xffffcc52));
            const float y=row?(36.f+20.f*(row-1)):0.f;
            label->SetArea({24.f*scale,y*scale,263.f*scale,(y+26.f)*scale});
            label->SetIgnoreMouse(true);
            label->SetVisible(true);
        }
    }
    wheelPreview->SetArea({origin.x,origin.y,origin.x+428.f*scale,origin.y+174.f*scale});
    if(!wheelPrompt){
        for(auto* ancestor=wheelSpace->GetParent();ancestor;ancestor=ancestor->GetParent()){
            if(auto* prompt=ancestor->FindWindowByID(chooseStagePrompt);visible(prompt)){
                wheelPrompt=prompt;
                break;
            }
        }
    }
    if(wheelPrompt && wheelPrompt->IsVisible())wheelPrompt->SetVisible(false);
    wheelPreview->SetVisible(true);
}
void updateWheel(IWindow* root){
    if(wheelSpace && (!inBranch(root,wheelSpace.get()) || !visible(wheelSpace.get())))clearWheel();
    if(!wheelSpace){
        auto* space=root->FindWindowByID(spaceStage);
        if(!visible(space))return;
        auto* group=space->GetParent();
        if(!group || !group->GetParent())return;
        auto* civ=group->GetParent()->FindWindowByID(civStage);
        if(!visible(civ) || !object_cast<IButton>(civ))return;
        wheelSpace=space;
        wheelButton=makeButton(*group,*civ,id("LivingPlanetWheel"),u"");
        wheelLabel=makeButton(*group,*civ,id("LivingPlanetWheelCaption"),universeName());
        if(!wheelButton || !wheelLabel){clearWheel();return;}
        object_cast<IButton>(wheelButton.get())->SetButtonDrawable(nullptr);
        wheelButton->SetDrawable(new LivingPlanetIcon(&universeIconHovered));
        auto* label=object_cast<IButton>(wheelLabel.get());
        label->SetButtonDrawable(nullptr);
        for(int state=0;state<8;++state)label->SetCaptionColor(StateIndices(state),Math::Color(0xffe8ffff));
        wheelLabel->SetDrawable(nullptr);
    }
    const auto r=wheelSpace->GetArea();
    const float d=r.GetWidth(),x=r.x1-1.45f*d,y=r.y1+.46f*d;
    const auto place=[](IWindow* w,const Math::Rectangle& r){
        const auto old=w->GetArea();
        if(old.x1!=r.x1 || old.x2!=r.x2 || old.y1!=r.y1 || old.y2!=r.y2)w->SetArea(r);
        if(!w->IsVisible())w->SetVisible(true);
    };
    place(wheelButton.get(),{x,y,x+d,y+d});
    place(wheelLabel.get(),{x-1.25f*d,y+d,x+2.25f*d,y+1.45f*d});
    updateWheelPreview();
}

std::optional<uint32_t> savedPlanetKey(const std::u16string& name){
    const auto* directory=Resource::Paths::GetSaveArea(Resource::SaveAreaID::GamesGame0);
    if(!directory || !directory->GetLocation())return {};
    const std::filesystem::path stem(name);
    if(stem.empty() || stem.has_parent_path() || stem.has_root_path() || stem==L"." || stem==L"..")return {};
    return native_save_card::planetKey(std::filesystem::path(directory->GetLocation())/(stem.wstring()+L".spo"));
}
struct SaveCard {
    IWindowPtr stage,icon;
    IDrawablePtr stockIcon;
    std::u16string name,stockStage;
    bool universe=false;
};
SaveCard saveCard;
void restoreSaveCard(){
    if(saveCard.universe){
        if(const auto caption=saveCard.stage->GetCaption();caption && std::u16string_view(caption)==universeName())
            saveCard.stage->SetCaption(saveCard.stockStage.c_str());
        if(saveCard.icon)saveCard.icon->SetDrawable(saveCard.stockIcon.get());
    }
    saveCard={};
}
void updateSaveCard(IWindow& root){
    // GGEGameStarUIv4 has separate compact and expanded save summaries.
    for(const auto& ids:{std::array<uint32_t,3>{0x05ff9352,0x046ea550,0x046ea523},
                                          {expandedSaveStage,expandedSaveName,0x046ea523}}){
        auto* stage=galleryRow(&root,ids[0]);
        auto* parent=stage?stage->GetParent():nullptr;
        auto* name=parent?parent->FindWindowByID(ids[1],false):nullptr;
        const auto* caption=name?name->GetCaption():nullptr;
        if(!caption || !*caption || !visible(name))continue;
        if(saveCard.stage.get()!=stage || saveCard.name!=caption){
            restoreSaveCard();
            saveCard.stage=stage;
            saveCard.name=caption;
            const auto key=savedPlanetKey(saveCard.name);
            saveCard.universe=key && native_galaxy::hasCampaign(*key);
            if(saveCard.universe){
                if(const auto stock=stage->GetCaption())saveCard.stockStage=stock;
                saveCard.icon=parent->FindWindowByID(ids[2],false);
                if(saveCard.icon){
                    saveCard.stockIcon=saveCard.icon->GetDrawable();
                    saveCard.icon->SetDrawable(new LivingPlanetIcon());
                }
            }
        }
        if(saveCard.universe){
            const auto* stageCaption=stage->GetCaption();
            if(!stageCaption || std::u16string_view(stageCaption)!=universeName()){
                if(stageCaption)saveCard.stockStage=stageCaption;
                stage->SetCaption(universeName());
            }
        }
        return;
    }
    restoreSaveCard();
}
bool install(IWindow* root){
    auto* activePlay=galleryRow(root,playRow);
    auto* activeAdventure=galleryRow(root,adventuresRow);
    if(!activePlay || !activeAdventure)return false;
    auto* anchor=root->FindWindowByID(galleryAnchor);
    auto* parent=anchor?anchor->GetParent():nullptr;
    if(!visible(parent))parent=activePlay->GetParent();
    // Nested rail panels sometimes end at the expansion button and clip new rows.
    // Choose a visible ancestor large enough for the complete selector.
    const float scale=rowHeight(*activePlay)/referenceRowHeight;
    const float required=(belowAdventures+4*referenceRowHeight+12.f)*scale;
    while(parent && parent!=root && parent->GetRealArea().GetHeight()<required)parent=parent->GetParent();
    if(!parent)return false;
    host=parent;
    play=activePlay;
    adventures=activeAdventure;
    constexpr const char16_t* labels[]={u"Архив кампаний",u"Новая игра",u"Продолжить",u"Прежний выпуск 2.1.0"};
    for(int row=0;row<int(buttons.size());++row){
        buttons[row]=makeButton(*host,*play,buttonIDs[row],labels[row]);
        if(!buttons[row]){remove();return false;}
    }
    return true;
}
void layout() {
    const auto& first=play->GetRealArea();
    const float height=rowHeight(*play);
    const float scale=height/referenceRowHeight;
    const float width=std::max(196.f*scale,first.GetWidth());
    float y=belowAdventures*scale;
    for(int row=0;row<int(buttons.size());++row){
        auto& button=buttons[row];
        const bool show=row==0 || (expanded && allowed(row));
        if(button->IsVisible()!=show)button->SetVisible(show);
        if(!show)continue;
        const float x=(railLeft+(row==0?0.f:12.f))*scale;
        const Math::Rectangle rect(x,y,x+width,y+height);
        const auto& old=button->GetArea();
        if(old.x1!=rect.x1 || old.y1!=rect.y1 || old.x2!=rect.x2 || old.y2!=rect.y2)
            button->SetArea(rect);
        y+=height+4.f*scale;
    }
}
bool ownsPoint(int row,Math::Point point) {
    auto* button=buttons[row].get();
    if(!visible(button) || !contains(button->GetRealArea(),point))return false;
    auto* top=windowAt(point);
    if(inBranch(button,top))return true;
    // Galaxies with a full-size decorative window can return a container even
    // when the new row is painted in front. Never hijack a different button.
    if(top && (object_cast<IButton>(top) || object_cast<IDialog>(top)))return false;
    if(!hitStockRow(play.get()) && !hitStockRow(adventures.get()))return false;
    if(!top || inBranch(top,button))return true;
    const char* name=top->GetComponentName();
    return name && std::strcmp(name,"Window")==0 && inBranch(mainWindow(),top);
}
Math::Point toUi(float x,float y,int width,int height){
    const auto& area=mainWindow()->GetRealArea();
    return {area.x1+x*area.GetWidth()/width,area.y1+y*area.GetHeight()/height};
}
int rowAt(float x,float y,int width,int height) {
    if(width<=0 || height<=0 || !available())return -1;
    auto p=toUi(x,y,width,height);
    if(wheelHit(p))return stageWheelRow;
    if(modalOpen())return -1;
    for(int row=0;row<int(buttons.size());++row)if(ownsPoint(row,p))return row;
    return -1;
}
}

void remove() {
    clearWheel();
    restoreSaveCard();
    for(auto& button:buttons){
        if(button && button->GetParent())button->GetParent()->RemoveWindow(button.get());
        button=nullptr;
    }
    play=nullptr;adventures=nullptr;host=nullptr;
    expanded=false;toggleRequested=false;canContinue=false;canLegacy=false;
    pending=Entry::None;pressedRow=-1;
}
void update(bool show,bool hasSave,bool hasLegacy){
    if(!show){remove();return;}
    auto* root=mainWindow();
    if(!root){remove();return;}
    if(host && (!inBranch(root,host.get()) || !visible(play.get()) || !visible(adventures.get())))remove();
    updateWheel(root);
    updateSaveCard(*root);
    if(!buttons[0] && !install(root))return;
    canContinue=hasSave;canLegacy=hasLegacy;
    if(toggleRequested){
        toggleRequested=false;
        expanded=!expanded;
    }
    layout();
}
bool available(){return mainWindow() && (visible(wheelButton.get()) || (visible(buttons[0].get()) && visible(play.get())));}
bool ready(){
    return visible(buttons[0].get()) && available() && !modalOpen() &&
        ownsPoint(0,midpoint(buttons[0]->GetRealArea()));
}
bool selectorOpen(){return available() && expanded;}
bool shortcut(Entry entry){
    if(entry==Entry::None || !available() || modalOpen())return false;
    // Gallery activation is independent of the hover hit of our specific row.
    if(!hitStockRow(play.get()) && !hitStockRow(adventures.get()) && !ready())return false;
    return queue(index(entry));
}
Entry takeEntry(){
    const auto current=pending;
    pending=Entry::None;
    return current;
}
bool takeStart(){return takeEntry()!=Entry::None;}
bool stageWheelOpen(){return visible(wheelSpace.get());}
void setWheelStatus(WheelStatus status){
    if(!visible(wheelLabel.get()))return;
    static constexpr const char16_t* captions[]={universeName(),u"Запуск…",u"Нужно открыть «Космос»",u"Откройте колесо снова"};
    wheelLabel->SetCaption(captions[static_cast<int>(status)]);
}
namespace {
void activateStockButton(const IWindowPtr& button){
    // Match the activation emitted by the native game-flow buttons.
    Message activation{};
    activation.source=button.get();
    activation.eventType=kMsgComponentActivated;
    const auto command=button->GetCommandID();
    activation.ComponentActivated.controlID=command?command:button->GetControlID();
    button->SendMsg(activation);
}
}
bool launchSpaceOnSelectedStar(){
    const auto button=wheelSpace;
    if(!visible(button.get()) || !button->GetParent()){
        setWheelStatus(WheelStatus::Unavailable);
        return false;
    }
    if(!button->IsEnabled()){
        setWheelStatus(WheelStatus::Locked);
        return false;
    }
    setWheelStatus(WheelStatus::Starting);
    activateStockButton(button);
    return true;
}
namespace {
// Panels and controls in Galactic Adventures' GGENewGameFlowUIv1-EP1.
constexpr uint32_t setupPages[]={0x05385d73,0x06775b6a,0x066108e1,0x06148f13,0x05385d5b,
    0x05385dc7,0x05945038,0x07d258bb,0x05385e09,0x05946370};
constexpr uint32_t randomizeAll=0x06451450, forward=0x05384d05, randomName=0x07d27876, nameField=0x07d275bb;
constexpr uint32_t spaceFinishPage=0x05385e09, spaceFinish=0x05951103;
constexpr uint32_t spaceRandomName=0x05a725b4, spaceNameField=0x05400fa5;
constexpr uint32_t creationOptions[]={0x054045ce,0x054045e3,0x05404617};
constexpr uint32_t stageLoadingTitle=0x05cbe0b0, cinematicLetterbox=0x045012ca, cinematicContinue=0x0445c99d;
IWindow* enabledSetupButton(IWindow* root,uint32_t id){
    auto* button=galleryRow(root,id);
    return button && button->IsEnabled() && object_cast<IButton>(button)?button:nullptr;
}
uint32_t activeSetupPage(IWindow* root){
    if(!root || !root->FindWindowByID(forward))return 0;
    for(const auto id:setupPages)if(galleryRow(root,id))return id;
    return 0;
}
}
bool solarSetupVisible(){return activeSetupPage(mainWindow())!=0;}
void writeSolarSetup(std::ostream& out){
    auto* root=mainWindow();
    if(!root)return;
    out<<"setup-page\t"<<std::hex<<activeSetupPage(root)<<'\n';
    IWindow::ExecuteHierarchy(root,[](IWindow* window,void* data){
        const auto id=window->GetControlID();
        if(!visible(window))return true;
        const auto caption=window->GetCaption();
        if(!object_cast<IButton>(window) && !object_cast<ITextEdit>(window) && (!caption || !*caption))return true;
        auto& out=*static_cast<std::ostream*>(data);
        const auto r=window->GetRealArea();
        out<<std::hex<<id<<'\t'<<window->GetCommandID()<<'\t'
           <<window->IsEnabled()<<'\t'<<hitStockRow(window)<<'\t'
           <<r.x1<<','<<r.y1<<','<<r.x2<<','<<r.y2;
        if(caption && *caption){
            out<<'\t';
            for(int i=0;i<200 && caption[i];++i)
                out<<char(caption[i]>=32 && caption[i]<=126?caption[i]:' ');
        }
        out<<'\n';
        return true;
    },&out);
}
bool closeSolarSetup(){
    constexpr uint32_t returnToGallery=0x0595e0a8;
    auto* root=mainWindow();
    if(!activeSetupPage(root))return false;
    const IWindowPtr back=root->FindWindowByID(returnToGallery);
    if(!back || !object_cast<IButton>(back.get()))return false;
    activateStockButton(back);
    return true;
}
bool solarLoadingTitleVisible(){
    auto* root=mainWindow();
    return root && galleryRow(root,stageLoadingTitle);
}
bool brandSolarLoadingTitle(){
    auto* root=mainWindow();
    auto* title=root?galleryRow(root,stageLoadingTitle):nullptr;
    if(!title)return false;
    const auto* label=universeLoadingCaption;
    const auto* caption=title->GetCaption();
    if(!caption || std::u16string_view(caption)!=label)title->SetCaption(label);
    return true;
}
void updateSavedLoadingTitle(bool inGallery,bool openingUniverse){
    static std::u16string expandedName;
    static bool universeSave=false;
    static ULONGLONG expandedSeen=0;
    static IWindowPtr brandedTitle;
    static std::u16string stockCaption;

    if(!inGallery && !universeSave && !brandedTitle)return;
    constexpr ULONGLONG resumeTransitionMs=6000;
    auto* root=mainWindow();
    const auto now=GetTickCount64();
    auto* title=root && universeSave?galleryRow(root,stageLoadingTitle):nullptr;
    if(title && !openingUniverse && (brandedTitle || now-expandedSeen<resumeTransitionMs)){
        if(title!=brandedTitle.get()){
            const auto* caption=title->GetCaption();
            stockCaption=caption?caption:u"";
            brandedTitle=title;
        }
        if(const auto* caption=title->GetCaption();!caption || std::u16string_view(caption)!=universeLoadingCaption)
            title->SetCaption(universeLoadingCaption);
        return;
    }
    if(brandedTitle){
        if(const auto* caption=brandedTitle->GetCaption();caption && std::u16string_view(caption)==universeLoadingCaption)
            brandedTitle->SetCaption(stockCaption.c_str());
        brandedTitle=nullptr;
        universeSave=false;
        expandedName.clear();
    }
    const bool choosingNewStage=openingUniverse ||
        (inGallery && root && (galleryRow(root,spaceStage) || activeSetupPage(root)));
    if(choosingNewStage || now-expandedSeen>=resumeTransitionMs){
        universeSave=false;
        expandedName.clear();
    }
    // Keep the resume identity briefly across the gallery-to-loading mode transition.
    if(!inGallery || choosingNewStage || !root)return;

    // The compact card can be shown by hovering. Only the expanded save card precedes native resume.
    auto* stage=galleryRow(root,expandedSaveStage);
    auto* parent=stage?stage->GetParent():nullptr;
    auto* name=parent?parent->FindWindowByID(expandedSaveName,false):nullptr;
    const auto* caption=visible(name)?name->GetCaption():nullptr;
    if(caption && *caption){
        if(expandedName!=caption){
            expandedName=caption;
            const auto key=savedPlanetKey(expandedName);
            universeSave=key && native_galaxy::hasCampaign(*key);
        }
        expandedSeen=now;
    }
}
bool solarOpeningCinematic(){
    auto* root=mainWindow();
    return root && galleryRow(root,cinematicLetterbox);
}
bool finishSolarOpeningCinematic(){
    auto* root=mainWindow();
    if(!root || !galleryRow(root,cinematicLetterbox))return false;
    const IWindowPtr ready=enabledSetupButton(root,cinematicContinue);
    if(!ready)return false;
    activateStockButton(ready);
    return true;
}
namespace {
// Controls from the native GlobalUISpace2-1 and timeline layouts.
constexpr uint32_t historyLauncher=0x044827b8,historyDone=0x0446e560;
constexpr uint32_t historySpaceCard=0x06299724,historySpaceHighlight=0x15503774;
IWindowPtr historyCard,historyHighlight,ascensionEvent;
bool historyHighlightWasVisible=false;
IWindowPtr historyTrack,previousSpaceTrack,stockTrackCursor;
struct TrackSegment {IWindowPtr window;Math::Rectangle area;};
std::array<TrackSegment,5> historyTrackSegments;
std::vector<IWindowPtr> spaceTrackHighlights;

void removeHistoryCard(){
    if(ascensionEvent && ascensionEvent->GetParent())ascensionEvent->GetParent()->RemoveWindow(ascensionEvent.get());
    ascensionEvent=nullptr;
    if(historyCard && historyCard->GetParent())historyCard->GetParent()->RemoveWindow(historyCard.get());
    historyCard=nullptr;
    if(historyHighlight)historyHighlight->SetVisible(historyHighlightWasVisible);
    historyHighlight=nullptr;
    if(historyTrackSegments.back().window)historyTrackSegments.back().window->SetVisible(true);
    for(auto& segment:historyTrackSegments){
        if(segment.window)segment.window->SetArea(segment.area);
        segment.window=nullptr;
    }
    for(const auto& highlight:spaceTrackHighlights)highlight->SetVisible(true);
    spaceTrackHighlights.clear();
    if(previousSpaceTrack && previousSpaceTrack->GetParent())
        previousSpaceTrack->GetParent()->RemoveWindow(previousSpaceTrack.get());
    previousSpaceTrack=nullptr;
    if(stockTrackCursor)stockTrackCursor->SetVisible(true);
    stockTrackCursor=nullptr;
    if(historyTrack && historyTrack->GetParent())historyTrack->GetParent()->RemoveWindow(historyTrack.get());
    historyTrack=nullptr;
}
void addUniverseTrack(IWindow& screen,IWindow& buttonStyle){
    if(historyTrack){
        historyTrackSegments.back().window->SetVisible(false);
        if(stockTrackCursor)stockTrackCursor->SetVisible(false);
        return;
    }
    constexpr uint32_t trackID=0x060be297,firstSegment=0x060be2e0,stockCursorID=0x060be38a;
    auto* track=screen.FindWindowByID(trackID);
    if(!visible(track))return;
    std::array<IWindow*,5> stages{};
    for(unsigned i=0;i<stages.size();++i){
        stages[i]=track->FindWindowByID(firstSegment+i);
        if(!visible(stages[i]))return;
    }
    const float w=track->GetRealArea().GetWidth()/6.f;
    const float h=stages.back()->GetRealArea().GetHeight();
    if(w<20.f || h<8.f)return;
    historyTrack=IWindow::CreatePanel(track);
    historyTrack->SetIgnoreMouse(true);
    historyTrack->SetDrawable(stages.back()->GetDrawable());
    historyTrack->SetLayoutArea({5.f*w+2.f,1.f,6.f*w-3.f,1.f+h});
    struct HighlightTarget {IWindow* source;IWindow* destination;float width,height;};
    HighlightTarget copy{stages.back(),historyTrack.get(),w-5.f,h};
    IWindow::ExecuteHierarchy(stages.back(),[](IWindow* window,void* data){
        const auto& copy=*static_cast<HighlightTarget*>(data);
        if(window->GetParent()!=copy.source || !visible(window) || !window->GetDrawable() ||
           window->GetRealArea().GetWidth()<copy.source->GetRealArea().GetWidth()*.65f)return true;
        auto* highlight=IWindow::CreatePanel(copy.destination);
        highlight->SetIgnoreMouse(true);
        highlight->SetDrawable(window->GetDrawable());
        highlight->SetArea({0.f,0.f,copy.width,copy.height});
        spaceTrackHighlights.emplace_back(window);
        window->SetVisible(false);
        return true;
    },&copy);
    for(unsigned i=0;i<stages.size();++i){
        historyTrackSegments[i]={stages[i],stages[i]->GetArea()};
        stages[i]->SetLayoutArea({float(i)*w+2.f,1.f,float(i+1)*w-3.f,1.f+h});
    }
    previousSpaceTrack=IWindow::CreatePanel(track);
    previousSpaceTrack->SetIgnoreMouse(true);
    previousSpaceTrack->SetDrawable(stages.back()->GetDrawable());
    previousSpaceTrack->SetShadeColor(Math::Color(0xff71869f));
    previousSpaceTrack->SetLayoutArea({4.f*w+2.f,1.f,5.f*w-3.f,1.f+h});
    stages.back()->SetVisible(false);
    if(auto* cursor=track->FindWindowByID(stockCursorID);visible(cursor)){
        stockTrackCursor=cursor;
        stockTrackCursor->SetVisible(false);
    }
    if(historyHighlight && historyHighlight->GetDrawable()){
        auto* rim=IWindow::CreatePanel(historyTrack.get());
        rim->SetIgnoreMouse(true);
        rim->SetDrawable(historyHighlight->GetDrawable());
        rim->SetArea({0.f,0.f,w-5.f,h});
    }
    auto* tag=IWindow::CreatePanel(historyTrack.get());
    tag->SetIgnoreMouse(true);
    tag->SetDrawable(new LivingPlanetIcon());
    tag->SetArea({6.f,2.f,h+2.f,h-2.f});
    const auto caption=makeButton(*historyTrack,buttonStyle,id("UniverseHistoryTrack"),universeName());
    if(caption){
        caption->SetIgnoreMouse(true);
        caption->SetVisible(true);
        caption->SetDrawable(nullptr);
        caption->SetArea({h,0.f,w-8.f,h});
        auto* button=object_cast<IButton>(caption.get());
        button->SetButtonDrawable(nullptr);
        for(int i=0;i<8;++i)button->SetCaptionColor(StateIndices(i),Math::Color(0xffe8ffff));
    }
}
void addAscension(IWindow& screen,IWindow& buttonStyle){
    if(ascensionEvent)return;
    static constexpr uint32_t eventID=0x94e2c6d2,portraitID=0x060c6db0,rankID=0x07f214c0,captionID=0x060c6ca8;
    struct Event {IWindow* window=nullptr;IWindow* portrait=nullptr;IWindow* caption=nullptr;} last;
    IWindow::ExecuteHierarchy(&screen,[](IWindow* window,void* data){
        if(window->GetControlID()!=eventID || !visible(window) || !window->GetParent() ||
           !window->FindWindowByID(rankID))return true;
        auto* portrait=window->FindWindowByID(portraitID);
        auto* caption=window->FindWindowByID(captionID);
        if(!portrait || !portrait->GetDrawable() || !caption || !caption->GetParent())return true;
        auto& last=*static_cast<Event*>(data);
        if(!last.window || window->GetArea().x1>last.window->GetArea().x1)last={window,portrait,caption};
        return true;
    },&last);
    if(!last.window)return;
    auto* parent=last.window->GetParent();
    const auto previous=last.window->GetArea();
    const float w=previous.GetWidth()*1.36f,h=previous.GetHeight()*1.30f;
    if(w<32.f || h<50.f)return;
    IWindow* frameStyle=historyCard.get();
    IWindow::ExecuteHierarchy(last.portrait->GetParent(),[](IWindow* window,void* data){
        // The stock promotion frame is the unlabelled panel anchored around the portrait.
        const auto area=window->GetArea();
        if(!window->GetControlID() && area.x1<0.f && area.y1<0.f && window->GetDrawable())
            *static_cast<IWindow**>(data)=window;
        return true;
    },&frameStyle);
    auto* card=IWindow::CreatePanel(parent);
    const auto label=makeButton(*card,buttonStyle,id("UniverseAscensionCaption"),u"Вознесение");
    if(!label){parent->RemoveWindow(card);return;}
    ascensionEvent=card;
    card->SetIgnoreMouse(true);
    const float x=previous.x2+34.f,y=previous.y1-(h-previous.GetHeight())*.5f;
    card->SetArea({x,y,x+w,y+h});
    auto* frame=IWindow::CreatePanel(card);
    frame->SetIgnoreMouse(true);
    frame->SetDrawable(frameStyle->GetDrawable());
    frame->SetArea({8.f,0.f,w-8.f,h*.75f});
    if(historyHighlight && historyHighlight->GetDrawable()){
        auto* rim=IWindow::CreatePanel(card);
        rim->SetIgnoreMouse(true);
        rim->SetDrawable(historyHighlight->GetDrawable());
        rim->SetArea({8.f,0.f,w-8.f,h*.75f});
    }
    auto* portrait=IWindow::CreatePanel(card);
    portrait->SetIgnoreMouse(true);
    portrait->SetDrawable(last.portrait->GetDrawable());
    portrait->SetArea({w*.17f,h*.06f,w*.83f,h*.73f});
    auto* emblem=IWindow::CreatePanel(card);
    emblem->SetIgnoreMouse(true);
    emblem->SetDrawable(new LivingPlanetIcon());
    emblem->SetArea({w*.69f,h*.53f,w*.88f,h*.53f+w*.19f});
    auto* titlePlate=IWindow::CreatePanel(card);
    titlePlate->SetIgnoreMouse(true);
    titlePlate->SetDrawable(last.caption->GetParent()->GetDrawable());
    titlePlate->SetArea({2.f,h*.76f,w-2.f,h*.89f});
    label->SetTextFontID(last.caption->GetTextFontID());
    label->SetDrawable(nullptr);
    label->SetIgnoreMouse(true);
    label->SetVisible(true);
    label->SetArea({4.f,h*.76f,w-4.f,h*.89f});
    auto* button=object_cast<IButton>(label.get());
    button->SetButtonDrawable(nullptr);
    for(int i=0;i<8;++i)button->SetCaptionColor(StateIndices(i),Math::Color(0xffe8ffff));
    card->BringToFront(label.get());
    const auto epilogue=makeButton(*card,buttonStyle,id("UniverseAscensionEpilogue"),
        u"Капитан стал божеством");
    if(epilogue){
        epilogue->SetTextFontID(last.caption->GetTextFontID());
        epilogue->SetIgnoreMouse(true);
        epilogue->SetVisible(true);
        epilogue->SetDrawable(nullptr);
        epilogue->SetArea({0.f,h*.89f,w,h*1.04f});
        auto* text=object_cast<IButton>(epilogue.get());
        text->SetButtonDrawable(nullptr);
        for(int i=0;i<8;++i)text->SetCaptionColor(StateIndices(i),Math::Color(0xffbdd9e9));
    }
}
}
bool openHistory(){
    auto* root=mainWindow();
    IWindowPtr launcher=root?galleryRow(root,historyLauncher):nullptr;
    if(!launcher || !launcher->IsEnabled())return false;
    activateStockButton(launcher);
    return true;
}
bool decorateHistory(){
    auto* root=mainWindow();
    if(!root)return false;
    auto* done=galleryRow(root,historyDone);
    auto* space=galleryRow(root,historySpaceCard);
    if(!space || !done || !space->GetParent())return false;
    auto* cards=space->GetParent();
    if(!historyCard || historyCard->GetParent()!=cards){
        removeHistoryCard();
        historyCard=IWindow::CreatePanel(cards);
        if(!historyCard)return false;
        historyCard->SetIgnoreMouse(true);
        historyCard->SetDrawable(space->GetDrawable());
        historyHighlight=space->FindWindowByID(historySpaceHighlight);
        if(historyHighlight){
            historyHighlightWasVisible=historyHighlight->IsVisible();
            auto* activeFrame=IWindow::CreatePanel(historyCard.get());
            activeFrame->SetIgnoreMouse(true);
            activeFrame->SetControlID(id("UniverseHistoryFrame"));
            activeFrame->SetDrawable(historyHighlight->GetDrawable());
        }
        auto* icon=IWindow::CreatePanel(historyCard.get());
        icon->SetIgnoreMouse(true);
        icon->SetDrawable(new LivingPlanetIcon());
        const auto label=makeButton(*historyCard,*done,id("UniverseHistoryTitle"),universeName());
        if(!label){removeHistoryCard();return false;}
        label->SetDrawable(nullptr);
        label->SetIgnoreMouse(true);
        label->SetVisible(true);
        object_cast<IButton>(label.get())->SetButtonDrawable(nullptr);
        for(int i=0;i<8;++i)object_cast<IButton>(label.get())->SetCaptionColor(StateIndices(i),Math::Color(0xffe8ffff));
        icon->SetControlID(id("UniverseHistoryIcon"));
    }
    const auto bounds=space->GetRealArea();
    const float w=bounds.GetWidth(),h=bounds.GetHeight();
    // The stage row is anchored by Maxis. Use its sibling coordinates.
    const float x=space->GetArea().x2+3.f,y=space->GetArea().y1;
    historyCard->SetArea({x,y,x+w,y+h});
    if(historyHighlight && historyHighlight->IsVisible())historyHighlight->SetVisible(false);
    if(auto* frame=historyCard->FindWindowByID(id("UniverseHistoryFrame")))frame->SetArea({5,4,w-4,h-4});
    const float size=std::min(w*.53f,h*.4f);
    auto* icon=historyCard->FindWindowByID(id("UniverseHistoryIcon"));
    auto* label=historyCard->FindWindowByID(id("UniverseHistoryTitle"));
    if(!icon || !label)return false;
    icon->SetArea({(w-size)*.5f,h*.23f,(w+size)*.5f,h*.23f+size});
    label->SetArea({0.f,h*.57f,w,h*.84f});
    addUniverseTrack(*root,*done);
    addAscension(*root,*done);
    return true;
}
void closeHistory(){
    removeHistoryCard();
    auto* root=mainWindow();
    IWindowPtr done=root?galleryRow(root,historyDone):nullptr;
    if(done)activateStockButton(done);
}
bool historyCloseHit(float x,float y){
    auto* root=mainWindow();
    auto* done=root?galleryRow(root,historyDone):nullptr;
    return done && inBranch(done,windowAt({x,y}));
}
bool stockDialogOpen(){return modalOpen();}
namespace {
    constexpr uint32_t editorDialogs=0xa1c68f50;
    bool hasCaption(IWindow* root,uint32_t table,uint32_t id){
        LocalizedString localized(table,id);
        const auto text=localized.GetText();
        struct Search {std::u16string_view text; bool found=false;} search{text?text:u""};
        if(search.text.empty())return false;
        IWindow::ExecuteHierarchy(root,[](IWindow* window,void* arg){
            auto& search=*static_cast<Search*>(arg);
            const auto caption=window->GetCaption();
            if(!caption || !visible(window))return true;
            const std::u16string_view actual(caption);
            constexpr std::u16string_view planetName=u"~generic0~";
            const auto placeholder=search.text.find(planetName);
            if(placeholder==search.text.npos){
                if(actual!=search.text)return true;
            }else{
                const auto prefix=search.text.substr(0,placeholder);
                const auto suffix=search.text.substr(placeholder+planetName.size());
                if(actual.size()<=prefix.size()+suffix.size() ||
                   actual.substr(0,prefix.size())!=prefix ||
                   actual.substr(actual.size()-suffix.size())!=suffix)return true;
            }
            search.found=true;
            return false;
        },&search);
        return search.found;
    }
}
bool acknowledgeStockSave(){
    auto* root=mainWindow();
    if(!root || !hasCaption(root,editorDialogs,0x04d96a84))return false;
    constexpr uint32_t closeMessage=0xfffffff1;
    IWindowPtr button=galleryRow(root,closeMessage);
    if(!button || !button->IsEnabled() || !object_cast<IButton>(button.get()))return false;
    activateStockButton(button);
    return true;
}
SolarReturnStep advanceSolarReturn(SolarReturnStep previous,bool saveCampaign){
    auto* root=mainWindow();
    if(!root)return SolarReturnStep::None;
    const auto buttonAt=[root](uint32_t id)->IWindowPtr{
        IWindowPtr candidate=galleryRow(root,id);
        return candidate && candidate->IsEnabled() && object_cast<IButton>(candidate.get())?candidate:IWindowPtr{};
    };
    constexpr uint32_t exitToMenu=0x02268ba4,saveDialogQuestion=0x01510d08,discardSave=0x05107b17,
        cancelSave=0x05107b19,confirmSave=0x05107b1a;
    if(previous==SolarReturnStep::SavedCampaign && acknowledgeStockSave())return SolarReturnStep::SaveAcknowledged;
    if(previous==SolarReturnStep::None || previous==SolarReturnStep::OpeningMenu){
        if(auto button=buttonAt(exitToMenu)){activateStockButton(button);return SolarReturnStep::Menu;}
        if(previous==SolarReturnStep::None){
            if(auto button=buttonAt(galleryAnchor)){activateStockButton(button);return SolarReturnStep::OpeningMenu;}
        }
    }
    if((previous==SolarReturnStep::Menu || previous==SolarReturnStep::SavePrompt) &&
       hasCaption(root,editorDialogs,0x04d96a85)){
        // The two-button confirmation uses the right slot for Quit and the left for Cancel.
        const auto button=buttonAt(buttonAt(cancelSave)?discardSave:confirmSave);
        if(button){activateStockButton(button);return SolarReturnStep::DiscardPrompt;}
    }
    if(previous==SolarReturnStep::Menu &&
       (galleryRow(root,saveDialogQuestion) || hasCaption(root,editorDialogs,0x04d96a86))){
        if(saveCampaign){
            if(auto button=buttonAt(confirmSave)){activateStockButton(button);return SolarReturnStep::SavedCampaign;}
            return previous;
        }
        const auto button=buttonAt(discardSave);
        if(button){activateStockButton(button);return SolarReturnStep::SavePrompt;}
    }
    return previous;
}
SetupAction advanceSolarSetup(uint32_t& randomizedPage){
    auto* root=mainWindow();
    const auto page=activeSetupPage(root);
    if(!page)return SetupAction::None;
    const bool requiresCreations=std::any_of(std::begin(creationOptions),std::end(creationOptions),
        [root](uint32_t id){return galleryRow(root,id)!=nullptr;});
    if(requiresCreations && randomizedPage!=page){
        const IWindowPtr defaults=root->FindWindowByID(randomizeAll);
        if(!defaults || !object_cast<IButton>(defaults.get()))return SetupAction::None;
        activateStockButton(defaults);
        randomizedPage=page;
        return SetupAction::Defaults;
    }
    const bool finalPage=page==spaceFinishPage;
    auto* name=object_cast<ITextEdit>(galleryRow(root,finalPage?spaceNameField:nameField));
    const IWindowPtr nameButton=enabledSetupButton(root,finalPage?spaceRandomName:randomName);
    if(name && name->GetTextLength()==0 && nameButton){
        activateStockButton(nameButton);
        return SetupAction::Name;
    }
    const IWindowPtr next=enabledSetupButton(root,finalPage?spaceFinish:forward);
    if(next){
        activateStockButton(next);
        return SetupAction::Next;
    }
    return SetupAction::None;
}
bool dismissSolarTutorial(bool offeredOptOut){
    auto* root=mainWindow();
    if(!root)return false;
    struct SearchAnswer { IWindowPtr answer; bool offeredOptOut; } search{{},offeredOptOut};
    IWindow::ExecuteHierarchy(root,[](IWindow* window,void* data){
        auto& search=*static_cast<SearchAnswer*>(data);
        const auto caption=window->GetCaption();
        if(search.answer || !caption || !visible(window))return true;
        const std::u16string_view text(caption);
        const auto has=[&](std::u16string_view phrase){return text.find(phrase)!=text.npos;};
        const bool command=has(u"already know how to command") || has(u"уже знаю, как управлять");
        const bool confident=has(u"know what I’m doing") || has(u"know what I'm doing") ||
            (has(u"know what I") && has(u"doing")) || has(u"знаю, что делаю");
        const bool goodbye=search.offeredOptOut && (text==u"Bye" || text==u"Bye!" || text==u"Bye." ||
            text==u"I'll be back soon." || text==u"До встречи");
        if(command || confident || goodbye){
            for(auto* control=window;control;control=control->GetParent()){
                if(object_cast<IButton>(control) && control->IsEnabled()){
                    search.answer=control;
                    break;
                }
            }
        }
        return true;
    },&search);
    if(!search.answer)return false;
    activateStockButton(search.answer);
    return true;
}
bool bounds(Entry entry,float& x,float& y,float& width,float& height){
    int row=index(entry);
    if(row<0 || row>=int(buttons.size()) || !visible(buttons[row].get()))return false;
    const auto rect=buttons[row]->GetRealArea();
    auto* root=mainWindow();
    if(!root)return false;
    const auto& area=root->GetRealArea();
    const auto client=game_window::clientSize();
    if(area.GetWidth()<=0 || area.GetHeight()<=0)return false;
    const float sx=client.x>0?client.x/area.GetWidth():1.f;
    const float sy=client.y>0?client.y/area.GetHeight():1.f;
    x=(rect.x1-area.x1)*sx;y=(rect.y1-area.y1)*sy;
    width=rect.GetWidth()*sx;height=rect.GetHeight()*sy;
    return width>0 && height>0;
}
bool bounds(float& x,float& y,float& width,float& height){
    return bounds(Entry::None,x,y,width,height);
}
bool pointerDown(float x,float y,int width,int height){
    pressedRow=rowAt(x,y,width,height);
    return pressedRow>=0;
}
bool pointerUp(float x,float y,int width,int height){
    const int original=pressedRow;pressedRow=-1;
    if(original<0 || rowAt(x,y,width,height)!=original)return false;
    if(original==stageWheelRow){pending=Entry::SolarStage;return true;}
    return queue(original);
}
void cancelPointer(){pressedRow=-1;}
}

