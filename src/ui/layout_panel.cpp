#include "ui/layout_panel.h"
#include <windowsx.h>
#include <commctrl.h>
#include <algorithm>

namespace ferry::layout {
namespace {
constexpr const wchar_t* names[]={L"最大化",L"居中 80%",L"左右均分",L"主次分屏",L"上下均分",L"主一辅二",L"三列均分",L"四宫格"};
constexpr UINT outsidePress=WM_APP+1;
constexpr int sidebar=752,choicesTop=112;
struct PanelMetrics {
    int columns,cardWidth,cardHeight,gap;
    constexpr int width() const {return sidebar+columns*cardWidth+(columns-1)*gap+20;}
    constexpr int height() const {return choicesTop+(pageSize/columns)*(cardHeight+gap)-gap+62;}
};
constexpr PanelMetrics grid{2,224,158,8},list{1,392,44,6};
HWND popup(const wchar_t* name,WNDPROC proc,void* owner,DWORD extra) {
    WNDCLASSW wc{};
    wc.lpfnWndProc=proc;wc.lpszClassName=name;wc.hInstance=GetModuleHandleW(nullptr);
    wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);RegisterClassW(&wc);
    return CreateWindowExW(WS_EX_NOACTIVATE|WS_EX_TOOLWINDOW|WS_EX_TOPMOST|extra,name,L"PaneFerry · 窗口布局",
        WS_POPUP|WS_CLIPCHILDREN,0,0,0,0,nullptr,nullptr,wc.hInstance,owner);
}
void fill(HDC dc,RECT r,COLORREF color,int radius=0) {
    auto brush=CreateSolidBrush(color);
    if(radius) {
        auto old=SelectObject(dc,brush);
        auto pen=SelectObject(dc,GetStockObject(NULL_PEN));
        RoundRect(dc,r.left,r.top,r.right,r.bottom,radius,radius);
        SelectObject(dc,pen);SelectObject(dc,old);
    } else FillRect(dc,&r,brush);
    DeleteObject(brush);
}
void label(HDC dc,RECT r,const std::wstring& text,HFONT font,COLORREF color,UINT align=DT_LEFT) {
    auto old=SelectObject(dc,font);
    SetTextColor(dc,color);SetBkMode(dc,TRANSPARENT);
    DrawTextW(dc,text.c_str(),-1,&r,align|DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS|DT_NOPREFIX);
    SelectObject(dc,old);
}
HFONT type(int size,int weight) {
    return CreateFontW(-size,0,0,0,weight,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,
                       CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Microsoft YaHei UI");
}
}
Overlay::~Overlay(){if(window_)DestroyWindow(window_);}
void Overlay::hide(){if(window_)ShowWindow(window_,SW_HIDE);}
void Overlay::show(Box work,const std::vector<Box>& cells,int selected,const std::wstring& text,bool invalid) {
    if(!window_) {
        window_=popup(L"PaneFerry.Zones",proc,this,WS_EX_LAYERED|WS_EX_TRANSPARENT);
        if(!window_) return;
        SetLayeredWindowAttributes(window_,RGB(0,0,0),116,LWA_ALPHA|LWA_COLORKEY);
    }
    cells_=cells;selected_=selected;label_=text;invalid_=invalid;
    for(auto& b:cells_) b={b.l-work.l,b.t-work.t,b.r-work.l,b.b-work.t};
    RECT rect{};
    if(!IsWindowVisible(window_) || !GetWindowRect(window_,&rect) ||
       rect.left!=work.l || rect.top!=work.t || rect.right!=work.r || rect.bottom!=work.b)
        SetWindowPos(window_,HWND_TOPMOST,work.l,work.t,work.width(),work.height(),SWP_NOACTIVATE|SWP_SHOWWINDOW);
    InvalidateRect(window_,nullptr,FALSE);
}
LRESULT CALLBACK Overlay::proc(HWND h,UINT msg,WPARAM w,LPARAM l) {
    if(msg==WM_NCCREATE) SetWindowLongPtrW(h,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams));
    auto self=reinterpret_cast<Overlay*>(GetWindowLongPtrW(h,GWLP_USERDATA));
    if(msg==WM_NCHITTEST) return HTTRANSPARENT;
    if(self && msg==WM_PAINT) {
        PAINTSTRUCT ps{};HDC dc=BeginPaint(h,&ps);
        RECT r{};GetClientRect(h,&r);fill(dc,r,0);
        for(int i=0;i<int(self->cells_.size());++i) {
            auto b=self->cells_[i];
            RECT cell{b.l+4,b.t+4,b.r-4,b.b-4};
            bool active=i==self->selected_;
            fill(dc,cell,active?(self->invalid_?RGB(190,48,54):RGB(19,138,116)):RGB(43,56,73),18);
            if(self->label_.empty()) {
                // During panel editing, keep the actual windows visible.
                int border=active?5:2;
                InflateRect(&cell,-border,-border);
                fill(dc,cell,0,12);
            } else if(active) {
                auto font=type(MulDiv(24,GetDpiForWindow(h),96),600);
                label(dc,cell,self->label_,font,RGB(255,255,255),DT_CENTER);
                DeleteObject(font);
            }
        }
        EndPaint(h,&ps);return 0;
    }
    return DefWindowProcW(h,msg,w,l);
}
LayoutPanel::~LayoutPanel() {
    clear();
    if(window_)DestroyWindow(window_);
    DeleteObject(font_);DeleteObject(heading_);DeleteObject(small_);
}
void LayoutPanel::clear() {
    for(auto& preview:dropPreviews_) preview.clear();
    clearCard();
    for(auto& preview:previews_) DwmUnregisterThumbnail(preview.handle);
    previews_.clear();
    for(auto button:buttons_) DestroyWindow(button);
    buttons_.clear();
}
void LayoutPanel::mouseDown(POINT screen) {
    // Called from the low-level mouse hook. Let the actual click reach its
    // target and defer all UI teardown until the hook has returned.
    RECT bounds{};
    if(window_ && !dragging() && IsWindowVisible(window_) &&
       GetWindowRect(window_,&bounds) && !PtInRect(&bounds,screen))
        PostMessageW(window_,outsidePress,session_,0);
}
void LayoutPanel::hide() {
    ++session_;
    drag_=-1;
    cancelPayload();
    if(window_ && GetCapture()==window_) ReleaseCapture();
    if(window_) ShowWindow(window_,SW_HIDE);
    clear();
}
bool LayoutPanel::show(const View& view) {
    if(!window_) window_=popup(L"PaneFerry.Layout",proc,this,0);
    if(!window_) return false;
    if(payload_>=0) cancelPayload();
    view_=view;
    if(drag_>=0) {
        // Preserve capture and DWM thumbnails while dragging the divider.
        auto cells=zones(diagram_,view.spec);
        int gap=px(4);
        for(int i=0;i<int(cells.size());++i) {
            auto& c=cells[i];
            SetWindowPos(GetDlgItem(window_,Cell+i),nullptr,c.l+gap,c.t+gap,c.width()-2*gap,c.height()-2*gap,
                         SWP_NOACTIVATE|SWP_NOZORDER);
            for(auto& preview:previews_) if(preview.id==Cell+i)
                fitPreview(preview,{c.l+gap,c.t+gap,c.r-gap,c.b-gap});
        }
        InvalidateRect(window_,nullptr,FALSE);
        return true;
    }
    auto area=view.screen.work;
    auto layout=view.grid?grid:list;
    int width=layout.width(),height=layout.height();
    double scale=std::min({view.screen.dpi/96.,double(area.width()-12)/width,double(area.height()-12)/height});
    if(scale<=0) return false;
    if(!font_ || scale_!=scale) {
        scale_=scale;
        DeleteObject(font_);DeleteObject(heading_);DeleteObject(small_);
        font_=type(px(14),400);heading_=type(px(20),600);small_=type(px(12),400);
    }
    DWORD light=1,n=sizeof(light);
    RegGetValueW(HKEY_CURRENT_USER,L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",L"AppsUseLightTheme",RRF_RT_REG_DWORD,nullptr,&light,&n);
    dark_=!light;
    BOOL dark=dark_;
    DwmSetWindowAttribute(window_,20,&dark,sizeof(dark));
    DWORD round=2;DwmSetWindowAttribute(window_,33,&round,sizeof(round));
    ink_=dark_?RGB(240,244,246):RGB(24,35,38);muted_=dark_?RGB(178,190,197):RGB(78,96,103);
    bg_=dark_?RGB(31,37,42):RGB(241,245,246);surface_=dark_?RGB(46,55,62):RGB(255,255,255);
    accent_=view.slate?RGB(63,99,149):RGB(36,106,85);
    tint_=view.slate?(dark_?RGB(54,73,97):RGB(211,226,245)):(dark_?RGB(46,75,67):RGB(208,233,225));
    HIGHCONTRASTW high{sizeof(high)};
    if(SystemParametersInfoW(SPI_GETHIGHCONTRAST,sizeof(high),&high,0) && (high.dwFlags&HCF_HIGHCONTRASTON)) {
        ink_=muted_=GetSysColor(COLOR_WINDOWTEXT);
        bg_=surface_=tint_=GetSysColor(COLOR_WINDOW);
        accent_=GetSysColor(COLOR_HIGHLIGHT);
    }
    SendMessageW(window_,WM_SETREDRAW,FALSE,0);
    clear();
    SetWindowPos(window_,HWND_TOPMOST,area.l+(area.width()-px(width))/2,area.t+(area.height()-px(height))/2,
                 px(width),px(height),SWP_NOACTIVATE);
    build();
    SendMessageW(window_,WM_SETREDRAW,TRUE,0);
    ShowWindow(window_,SW_SHOWNOACTIVATE);
    RedrawWindow(window_,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN);
    return true;
}
void LayoutPanel::button(int id,Box rect,const std::wstring& text,bool enabled) {
    auto h=CreateWindowExW(0,L"BUTTON",text.c_str(),WS_CHILD|WS_VISIBLE|BS_OWNERDRAW,
                           rect.l,rect.t,rect.width(),rect.height(),window_,reinterpret_cast<HMENU>(INT_PTR(id)),
                           GetModuleHandleW(nullptr),nullptr);
    EnableWindow(h,enabled && (!view_.busy || id==VK_ESCAPE));
    if((id>=Choice && id<Choice+pageSize) || (id>=Cell && id<Cell+4))
        SetWindowSubclass(h,tileProc,1,reinterpret_cast<DWORD_PTR>(this));
    buttons_.push_back(h);
}
void LayoutPanel::addPreview(int id,Ref ref,Box button) {
    HTHUMBNAIL thumb{};
    if(!ref.alive() || FAILED(DwmRegisterThumbnail(window_,ref.h,&thumb))) return;
    previews_.push_back({id,thumb,{}});
    fitPreview(previews_.back(),button);
}
void LayoutPanel::fitPreview(Preview& preview,Box button) {
    auto b=button;
    if(preview.id<Choice) {
        b={b.l+px(8),b.t+px(26),b.r-px(8),b.b-px(28)};
    } else if(view_.grid) {
        b={b.l+px(6),b.t+px(5),b.r-px(6),b.b-px(39)};
    } else b={b.l+px(7),b.t+px(5),b.l+px(61),b.b-px(5)};
    DWM_THUMBNAIL_PROPERTIES p{};
    p.dwFlags=DWM_TNP_VISIBLE;
    preview.image={};
    SIZE src{};
    if(b.width()>=px(12) && b.height()>=px(18) &&
       SUCCEEDED(DwmQueryThumbnailSourceSize(preview.handle,&src)) && src.cx>0 && src.cy>0) {
        double ratio=std::min(double(b.width())/src.cx,double(b.height())/src.cy);
        int w=std::max(1,int(src.cx*ratio)),h=std::max(1,int(src.cy*ratio));
        int x=b.l+(b.width()-w)/2,y=b.t+(b.height()-h)/2;
        p.dwFlags|=DWM_TNP_RECTDESTINATION;
        p.fVisible=TRUE;
        p.rcDestination={x,y,x+w,y+h};
        preview.image={x,y,x+w,y+h};
    }
    if(FAILED(DwmUpdateThumbnailProperties(preview.handle,&p))) preview.image={};
}
void LayoutPanel::build() {
    auto layout=view_.grid?grid:list;
    int width=layout.width(),height=layout.height();
    int extra=height-list.height();
    auto rect=[&](int x,int y,int w,int h){return Box{px(x),px(y),px(x+w),px(y+h)};};
    if(view_.total>1) button(VK_TAB,rect(width-244,18,148,36),L"显示器 "+std::to_wstring(view_.display+1)+L"  ·  Tab");
    button(VK_ESCAPE,rect(width-86,18,66,36),L"关闭");
    int templateHeight=76+extra/8;
    for(int i=0;i<8;++i)
        button('1'+i,rect(20+104*(i%2),84+extra/4+(templateHeight+7)*(i/2),96,templateHeight),
               std::to_wstring(i+1)+L" "+names[i]);
    auto s=view_.spec;
    bool mirror=s.pattern==Pattern::wide || s.pattern==Pattern::mainSide;
    button('M',rect(530,369+3*extra/4,92,34),L"镜像 M",mirror);
    button('R',rect(632,369+3*extra/4,92,34),L"重置 R",s.pattern>=Pattern::split);
    auto a=view_.screen.work;
    double fit=std::min(double(px(460))/a.width(),double(px(270+extra/2))/a.height());
    int w=int(fit*a.width()),h=int(fit*a.height());
    int x=px(491)-w/2,y=px(218+extra/2)-h/2;
    diagram_={x,y,x+w,y+h};
    auto cells=zones(diagram_,s);
    for(int i=0;i<int(cells.size());++i) {
        auto c=cells[i];int g=px(4);
        auto name=view_.occupants[i];
        if(name.empty()) name=L"＋  放入窗口";
        Box bounds{c.l+g,c.t+g,c.r-g,c.b-g};
        button(Cell+i,bounds,name);
        for(auto& choice:view_.choices) if(choice.slot==i) addPreview(Cell+i,choice.ref,bounds);
    }
    button(GridView,rect(width-166,74,70,30),L"方格");
    button(ListView,rect(width-90,74,70,30),L"列表");
    int page=view_.candidate/pageSize;
    for(int j=0;j<pageSize && page*pageSize+j<int(view_.choices.size());++j) {
        auto& choice=view_.choices[page*pageSize+j];
        auto c=rect(sidebar+(layout.cardWidth+layout.gap)*(j%layout.columns),
                    choicesTop+(layout.cardHeight+layout.gap)*(j/layout.columns),layout.cardWidth,layout.cardHeight);
        button(Choice+j,c,choice.title);
        addPreview(Choice+j,choice.ref,c);
    }
    if(view_.choices.size()>pageSize) {
        button(PrevPage,rect(width-186,height-45,80,32),L"上一页",page>0);
        button(NextPage,rect(width-100,height-45,80,32),L"下一页",(page+1)*pageSize<int(view_.choices.size()));
    }
}
void LayoutPanel::drawButton(const DRAWITEMSTRUCT& item) {
    auto dc=item.hDC;auto r=item.rcItem;int id=int(item.CtlID);
    bool pattern=id>='1' && id<='8';
    bool cell=id>=Cell && id<Cell+4;
    bool choice=id>=Choice && id<Choice+pageSize;
    bool selected=(id==GridView && view_.grid) || (id==ListView && !view_.grid) ||
                  (pattern && id-'1'==int(view_.spec.pattern)) ||
                  (cell && id-Cell==(moving_?hover_:view_.selected)) ||
                  (choice && (moving_?payload_==id:view_.candidate%pageSize==id-Choice));
    fill(dc,r,bg_);
    fill(dc,r,(selected || (item.itemState&ODS_SELECTED))?accent_:cell?tint_:surface_,px(12));
    auto color=selected || (item.itemState&ODS_SELECTED)?RGB(255,255,255):ink_;
    if(item.itemState&ODS_DISABLED) color=selected?RGB(230,230,230):muted_;
    if(id==GridView || id==ListView) {
        if(id==GridView) {
            for(int i=0;i<4;++i) {
                int x=px(11+7*(i%2)),y=px(9+7*(i/2));
                fill(dc,{x,y,x+px(5),y+px(5)},color,px(2));
            }
        } else for(int y:{9,14,19}) fill(dc,{px(11),px(y),px(23),px(y+2)},color);
        r.left=px(23);
    }
    if(pattern) {
        int inset=px(view_.grid?12:19),bottom=px(view_.grid?59:43);
        auto sample=zones({inset,px(view_.grid?16:10),r.right-inset,bottom},preset(Pattern(id-'1')));
        for(auto c:sample) fill(dc,{c.l+1,c.t+1,c.r-1,c.b-1},selected?RGB(234,248,242):accent_,px(4));
        r.top=bottom+px(1);
    }
    if(choice) {
        auto& tile=view_.choices.at(view_.candidate/pageSize*pageSize+id-Choice);
        auto tag=tile.slot>=0?L"区 "+std::to_wstring(tile.slot+1):tile.local?L"本屏":L"外屏";
        auto secondary=selected || (item.itemState&ODS_SELECTED)?color:muted_;
        int left=px(view_.grid?9:69),top=view_.grid?r.bottom-px(38):px(3);
        int right=r.right-px(view_.grid?9:51);
        if(view_.grid) {
            fill(dc,{px(5),px(4),r.right-px(5),top},selected?tint_:bg_,px(7));
            label(dc,{r.right-px(44),top+px(20),r.right-px(5),r.bottom-px(3)},tag,small_,secondary,DT_CENTER);
        } else label(dc,{r.right-px(49),0,r.right-px(5),r.bottom},tag,small_,secondary,DT_CENTER);
        bool preview=std::any_of(previews_.begin(),previews_.end(),[id](auto& p){return p.id==id && p.image.valid();});
        if(!preview && tile.icon) {
            int cx=view_.grid?r.right/2:px(34),cy=view_.grid?top/2:r.bottom/2;
            int radius=px(view_.grid?20:12);
            DrawIconEx(dc,cx-radius,cy-radius,tile.icon,2*radius,2*radius,0,nullptr,DI_NORMAL);
        }
        label(dc,{left,top,right,top+px(20)},tile.title,font_,color);
        if(!tile.detail.empty())
            label(dc,{left,top+px(20),view_.grid?r.right-px(45):right,r.bottom-px(3)},tile.detail,small_,secondary);
        return;
    }
    if(cell) {
        auto slot=id-Cell;
        auto name=view_.occupants[slot];
        bool over=moving_ && hover_==slot;
        std::wstring title=L"区域 "+std::to_wstring(slot+1);
        if(over) {
            bool assigned=payload_<Choice || view_.choices.at(view_.candidate/pageSize*pageSize+payload_-Choice).member;
            title=name.empty()?L"松开放置":assigned?L"松开交换":L"松开替换";
        } else if(!moving_ && view_.blocked[slot] && name.empty()) title=L"尺寸不足";
        int middle=r.bottom/2;
        InflateRect(&r,-px(7),0);
        if(!name.empty() && r.bottom>=px(72)) {
            label(dc,{r.left,0,r.right,px(26)},title,font_,selected?color:muted_,DT_CENTER);
            r.top=r.bottom-px(28);
        } else if(r.bottom>=px(62)) {
            label(dc,{r.left,middle-px(26),r.right,middle},title,font_,selected?color:muted_,DT_CENTER);
            r.top=middle;r.bottom=middle+px(26);
        } else if(over) {label(dc,r,title,font_,color,DT_CENTER);return;}
    }
    wchar_t text[512]{};
    GetWindowTextW(item.hwndItem,text,512);
    InflateRect(&r,-px(3),0);
    if(cell && !moving_ && view_.blocked[id-Cell] && view_.occupants[id-Cell].empty())
        label(dc,r,L"换一个窗口",font_,color,DT_CENTER);
    else label(dc,r,text,font_,color,DT_CENTER);
}
void LayoutPanel::paint(HDC dc) {
    auto layout=view_.grid?grid:list;
    int width=layout.width(),height=layout.height();
    int controls=369+3*(height-list.height())/4;
    RECT r{}; GetClientRect(window_,&r);fill(dc,r,bg_);
    label(dc,{px(22),px(10),px(800),px(60)},L"窗口布局   ·   "+view_.title,heading_,ink_);
    fill(dc,{px(737),px(78),px(738),px(height-15)},tint_);
    auto count=std::to_wstring(view_.choices.size());
    label(dc,{px(754),px(73),px(width-170),px(105)},L"当前窗口  ("+count+L")",font_,ink_);
    if(view_.choices.empty()) label(dc,{px(sidebar),px(choicesTop),px(width-20),px(height-62)},L"没有可用窗口",font_,muted_,DT_CENTER);
    if(view_.choices.size()>pageSize) {
        auto page=std::to_wstring(view_.candidate/pageSize+1)+L" / "+std::to_wstring((view_.choices.size()+pageSize-1)/pageSize);
        label(dc,{px(754),px(height-45),px(width-196),px(height-13)},page,font_,muted_);
    }
    {
        auto s=view_.spec;
        std::wstring ratios=names[int(s.pattern)];
        if(s.pattern>=Pattern::split) {
            ratios+=L"   ";
            for(auto d:dividers(view_.screen.work,s)) {
                auto a=view_.screen.work;
                auto fraction=d.axis==1?double(d.value-a.t)/a.height():double(d.value-a.l)/a.width();
                ratios+=std::to_wstring(std::lround(fraction*100))+L"%  ";
            }
        }
        for(auto d:dividers(diagram_,s)) {
            int mid=(d.start+d.end)/2;
            RECT grip=d.axis==1?RECT{mid-px(13),d.value-px(1),mid+px(13),d.value+px(2)}:
                                RECT{d.value-px(1),mid-px(13),d.value+px(2),mid+px(13)};
            fill(dc,grip,muted_,px(3));
        }
        label(dc,{px(263),px(controls-2),px(524),px(controls+36)},ratios,font_,muted_);
    }
    auto hint=view_.picking?L"方向键选择窗口     Enter 填入高亮区     Backspace 选择分区     Esc 结束":
        L"拖动窗口放入分区，拖动分区可交换     1–8 选模板     方向键选区     Enter 放置     Esc 结束";
    label(dc,{px(20),px(height-43),px(726),px(height-9)},view_.busy?L"正在放置窗口…":view_.notice.empty()?hint:view_.notice,
          font_,view_.notice.empty()?muted_:dark_?RGB(255,172,157):RGB(161,54,29));
}
int LayoutPanel::dividerAt(int x,int y) const {
    if(view_.busy || payload_>=0) return -1;
    auto lines=dividers(diagram_,view_.spec);
    for(int i=0;i<int(lines.size());++i) if(lines[i].hit(x,y,px(5))) return i;
    return -1;
}
void LayoutPanel::DropPreview::clear() {
    if(thumbnail) {DwmUnregisterThumbnail(thumbnail);thumbnail=nullptr;}
    if(window) {DestroyWindow(window);window=nullptr;}
}
void LayoutPanel::DropPreview::show(HWND panel,Ref source,Box cell) {
    if(!source.alive() || !cell.valid()) return;
    // A live DWM surface in the actual work area. No movement or focus
    // change is committed to either application until the drop succeeds.
    window=popup(L"PaneFerry.DropPreview",DefWindowProcW,nullptr,WS_EX_TRANSPARENT);
    if(!window) return;
    if(FAILED(DwmRegisterThumbnail(window,source.h,&thumbnail))) {clear();return;}
    DWM_THUMBNAIL_PROPERTIES props{};
    props.dwFlags=DWM_TNP_VISIBLE|DWM_TNP_RECTDESTINATION;
    props.fVisible=TRUE;
    props.rcDestination={0,0,cell.width(),cell.height()};
    if(!SetWindowPos(window,panel,cell.l,cell.t,cell.width(),cell.height(),SWP_NOACTIVATE) ||
       FAILED(DwmUpdateThumbnailProperties(thumbnail,&props))) {
        clear();return;
    }
    ShowWindow(window,SW_SHOWNOACTIVATE);
    SetWindowPos(window,panel,0,0,0,0,SWP_NOACTIVATE|SWP_NOSIZE|SWP_NOMOVE);
}
void LayoutPanel::previewDrop(int slot) {
    for(auto& preview:dropPreviews_) preview.clear();
    if(slot<0 || payload_<0) return;
    auto occupant=[&](int index) -> const Tile* {
        for(auto& tile:view_.choices) if(tile.slot==index) return &tile;
        return nullptr;
    };
    auto source=dragSource();
    if(!source || source->slot==slot || !source->ref.alive()) return;
    auto cells=zones(view_.screen.work,view_.spec);
    auto limit=minimum(source->ref.h,view_.screen.dpi);
    if(!limit || !limit->fits(cells[slot])) return;
    dropPreviews_[0].show(window_,source->ref,cells[slot]);
    auto peer=occupant(slot);
    if(!peer) return;
    if(source->slot>=0) dropPreviews_[1].show(window_,peer->ref,cells[source->slot]);
    else if(!source->local) dropPreviews_[1].show(window_,peer->ref,Snapshot::read(source->ref.h).returnBox());
}
const Tile* LayoutPanel::dragSource() const {
    if(payload_>=Choice) return &view_.choices.at(view_.candidate/pageSize*pageSize+payload_-Choice);
    for(auto& tile:view_.choices) if(tile.slot==payload_-Cell) return &tile;
    return nullptr;
}
void LayoutPanel::clearCard() {
    if(dragCard_) {DestroyWindow(dragCard_);dragCard_=nullptr;}
}
void LayoutPanel::moveCard(POINT pt) {
    ClientToScreen(window_,&pt);
    int w=px(168),h=px(100),gap=px(16);
    POINT pos{pt.x+gap,pt.y+gap};
    MONITORINFO monitor{sizeof(monitor)};
    if(GetMonitorInfoW(MonitorFromPoint(pt,MONITOR_DEFAULTTONEAREST),&monitor)) {
        if(pos.x+w>monitor.rcWork.right) pos.x=pt.x-gap-w;
        if(pos.y+h>monitor.rcWork.bottom) pos.y=pt.y-gap-h;
    }
    // UpdateLayeredWindow retains the original bitmap. Moving the card
    // never reads the desktop again or asks the source application to paint.
    if(dragCard_) {
        SetWindowPos(dragCard_,nullptr,pos.x,pos.y,0,0,SWP_NOACTIVATE|SWP_NOSIZE|SWP_NOZORDER);
        return;
    }
    auto source=dragSource();
    if(!source || !source->ref.alive()) return;
    dragCard_=popup(L"PaneFerry.DragCard",DefWindowProcW,nullptr,WS_EX_LAYERED|WS_EX_TRANSPARENT);
    if(!dragCard_) return;
    auto screen=GetDC(nullptr);
    auto dc=CreateCompatibleDC(screen);
    auto bitmap=CreateCompatibleBitmap(screen,w,h);
    if(dc && bitmap) {
        auto old=SelectObject(dc,bitmap);
        constexpr auto key=RGB(255,0,255);
        fill(dc,{0,0,w,h},key);
        fill(dc,{0,0,w,h},accent_,px(14));
        fill(dc,{px(2),px(2),w-px(2),h-px(2)},surface_,px(12));
        int bottom=h-px(27);
        bool captured=false;
        // Copy just the composited thumbnail inside our visible panel. The
        // source itself may be minimized, occluded or on a different screen.
        for(auto& preview:previews_) {
            if(preview.id!=payload_ || !preview.image.valid()) continue;
            auto b=preview.image;
            POINT origin{b.l,b.t};
            ClientToScreen(window_,&origin);
            POINT middle{origin.x+b.width()/2,origin.y+b.height()/2};
            if(GetAncestor(WindowFromPoint(middle),GA_ROOT)!=window_) break;
            double fit=std::min(double(w-px(14))/b.width(),double(bottom-px(7))/b.height());
            int tw=std::max(1,int(b.width()*fit)),th=std::max(1,int(b.height()*fit));
            SetStretchBltMode(dc,HALFTONE);
            SetBrushOrgEx(dc,0,0,nullptr);
            captured=StretchBlt(dc,(w-tw)/2,px(7)+(bottom-px(7)-th)/2,tw,th,screen,
                                origin.x,origin.y,b.width(),b.height(),SRCCOPY|CAPTUREBLT)!=FALSE;
            break;
        }
        if(!captured && source->icon)
            DrawIconEx(dc,w/2-px(16),bottom/2-px(16),source->icon,px(32),px(32),0,nullptr,DI_NORMAL);
        label(dc,{px(7),bottom,w-px(7),h-px(3)},source->title,font_,ink_,DT_CENTER);
        SIZE size{w,h};
        POINT from{};
        if(UpdateLayeredWindow(dragCard_,screen,&pos,&size,dc,&from,key,nullptr,ULW_COLORKEY))
            ShowWindow(dragCard_,SW_SHOWNOACTIVATE);
        SelectObject(dc,old);
    }
    if(bitmap) DeleteObject(bitmap);
    if(dc) DeleteDC(dc);
    ReleaseDC(nullptr,screen);
}
void LayoutPanel::cancelPayload() {
    clearCard();
    previewDrop(-1);
    payload_=-1;hover_=-1;moving_=false;
    if(window_) KillTimer(window_,1);
    if(window_ && GetCapture()==window_) ReleaseCapture();
    for(auto button:buttons_) InvalidateRect(button,nullptr,FALSE);
}
void LayoutPanel::track(POINT pt,bool end) {
    if(!moving_ && (std::abs(pt.x-down_.x)>=px(4) || std::abs(pt.y-down_.y)>=px(4))) {
        if(payload_<Choice && view_.occupants[payload_-Cell].empty()) {cancelPayload();return;}
        moving_=true;
        for(auto button:buttons_) InvalidateRect(button,nullptr,FALSE);
    }
    int slot=hit(zones(diagram_,view_.spec),pt.x,pt.y);
    if(moving_) {
        if(!end) moveCard(pt);
        if(slot!=hover_) {
            hover_=slot;
            if(!end) previewDrop(slot);
            for(auto button:buttons_) InvalidateRect(button,nullptr,FALSE);
        }
        SetCursor(LoadCursorW(nullptr,slot<0?IDC_NO:IDC_HAND));
    }
    if(!end) return;
    int control=payload_;
    bool click=!moving_;
    cancelPayload();
    if(click) {press(control);return;}
    if(slot>=0 && control!=Cell+slot) assign(control,slot);
}
LRESULT CALLBACK LayoutPanel::tileProc(HWND h,UINT msg,WPARAM w,LPARAM l,UINT_PTR,DWORD_PTR data) {
    auto p=reinterpret_cast<LayoutPanel*>(data);
    if(msg==WM_MOUSEACTIVATE) return MA_NOACTIVATE;
    if(msg==WM_LBUTTONDOWN && !p->view_.busy) {
        int id=GetDlgCtrlID(h);
        p->payload_=id;
        p->down_={GET_X_LPARAM(l),GET_Y_LPARAM(l)};
        MapWindowPoints(h,p->window_,&p->down_,1);
        SetCapture(p->window_);
        SetTimer(p->window_,1,16,nullptr);
        return 0;
    }
    // A no-activate popup may receive the release through a child instead.
    if((msg==WM_MOUSEMOVE || msg==WM_LBUTTONUP) && p->payload_>=0) {
        POINT pt{GET_X_LPARAM(l),GET_Y_LPARAM(l)};
        MapWindowPoints(h,p->window_,&pt,1);
        p->track(pt,msg==WM_LBUTTONUP);
        return 0;
    }
    if(msg==WM_NCDESTROY) RemoveWindowSubclass(h,tileProc,1);
    return DefSubclassProc(h,msg,w,l);
}
LRESULT CALLBACK LayoutPanel::proc(HWND h,UINT msg,WPARAM w,LPARAM l) {
    if(msg==WM_NCCREATE) SetWindowLongPtrW(h,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams));
    auto p=reinterpret_cast<LayoutPanel*>(GetWindowLongPtrW(h,GWLP_USERDATA));
    if(!p) return DefWindowProcW(h,msg,w,l);
    switch(msg) {
    case WM_MOUSEACTIVATE:return MA_NOACTIVATE;
    case WM_ERASEBKGND:return 1;
    case WM_PAINT:{PAINTSTRUCT ps{};auto dc=BeginPaint(h,&ps);p->paint(dc);EndPaint(h,&ps);return 0;}
    case WM_DRAWITEM:p->drawButton(*reinterpret_cast<DRAWITEMSTRUCT*>(l));return TRUE;
    case WM_COMMAND:if(HIWORD(w)==BN_CLICKED && p->press) p->press(LOWORD(w));return 0;
    case WM_CLOSE:if(p->press)p->press(VK_ESCAPE);return 0;
    case outsidePress:
        // A stale click must not close a newly opened layout or steal focus.
        if(w==p->session_ && !p->dragging() && p->press) p->press(0);
        return 0;
    case WM_SETCURSOR:{
        POINT pt{};GetCursorPos(&pt);ScreenToClient(h,&pt);
        int i=p->dividerAt(pt.x,pt.y);
        if(i<0)break;
        auto d=dividers(p->diagram_,p->view_.spec)[i];
        SetCursor(LoadCursorW(nullptr,d.axis==1?IDC_SIZENS:IDC_SIZEWE));return TRUE;
    }
    case WM_LBUTTONDOWN:
        p->drag_=p->dividerAt(GET_X_LPARAM(l),GET_Y_LPARAM(l));
        if(p->drag_>=0) {p->initial_=p->view_.spec;SetCapture(h);}
        return 0;
    case WM_TIMER:
        // A non-activating popup may stop receiving move/up messages when
        // the pointer leaves it. Keep the card moving without taking focus.
        if(w==1 && p->payload_>=0) {
            POINT pt{};
            RECT bounds{};
            if(!(GetAsyncKeyState(GetSystemMetrics(SM_SWAPBUTTON)?VK_RBUTTON:VK_LBUTTON)&0x8000))
                p->cancelPayload();
            else if(GetCursorPos(&pt) && GetWindowRect(h,&bounds) && !PtInRect(&bounds,pt)) {
                ScreenToClient(h,&pt);
                p->track(pt,false);
            }
        }
        return 0;
    case WM_CANCELMODE:case WM_CAPTURECHANGED:
        if(p->payload_>=0) p->cancelPayload();
        if(p->drag_>=0) {
            p->drag_=-1;
            if(GetCapture()==h) ReleaseCapture();
            p->resize(p->initial_,false);
        }
        return 0;
    case WM_MOUSEWHEEL:
        if(!p->dragging() && p->view_.choices.size()>pageSize)
            p->press(GET_WHEEL_DELTA_WPARAM(w)>0?PrevPage:NextPage);
        return 0;
    case WM_MOUSEMOVE:case WM_LBUTTONUP:
        if(p->payload_>=0) {
            p->track({GET_X_LPARAM(l),GET_Y_LPARAM(l)},msg==WM_LBUTTONUP);return 0;
        }
        if(p->drag_>=0) {
            if(msg==WM_MOUSEMOVE && !(w&MK_LBUTTON)) return 0;
            auto spec=p->initial_;
            auto area=p->view_.screen.work;
            auto lines=dividers(area,spec,p->view_.existing?p->view_.limits:Limits{});
            auto line=lines.at(p->drag_);
            auto diagram=p->diagram_;
            bool y=line.axis==1;
            int length=y?diagram.height():diagram.width();
            if(length<=0) return 0;
            int range=y?area.height():area.width();
            int offset=y?area.t:area.l;
            int pointer=y?GET_Y_LPARAM(l)-diagram.t:GET_X_LPARAM(l)-diagram.l;
            int pad=MulDiv(p->px(26),range,length);
            line.low=std::max(line.low,offset+pad);
            line.high=std::min(line.high,offset+range-pad);
            if(spec.pattern==Pattern::thirds) {
                if(line.axis==0) line.high=std::min(line.high,lines[1].value-pad);
                else line.low=std::max(line.low,lines[0].value+pad);
            }
            adjust(spec,area,line,offset+MulDiv(pointer,range,length));
            if(msg==WM_LBUTTONUP) {p->drag_=-1;ReleaseCapture();}
            p->resize(spec,msg==WM_LBUTTONUP);
        }
        return 0;
    }
    return DefWindowProcW(h,msg,w,l);
}
}
