#include "textbox_ui.h"
#include "text_line_layout.h"
#include "engine_config.h"
#include <algorithm>
namespace OpenEXhibit {
std::vector<std::string> TextboxUI::paginateDialogue(const std::string& text){
    if(text.empty())return {""};
    auto* font=getStyleFont(text,false);
    if(!font||m_currentStyle.textRect.w<=0)return {text};
    // Ordinary lines use the full field; only a page's final line needs a cursor.
    // Keep the result fixed before typing so words cannot jump mid-animation.
    const int width=m_currentStyle.textRect.w;
    auto lines=getRenderedLines(font,text,width);
    const int height=std::max(1,m_currentStyle.textRect.h-m_currentStyle.rubyOffset);
    const int step=text_layout::lineStep(m_currentStyle.lineHeight,EngineConfig::instance().fontSize,hasStyle(0)?m_styles.at(0).fontSize:24);
    const int rows=std::max(1,1+(height-TTF_FontHeight(font))/step);
    std::vector<std::string> pages;
    for(size_t i=0;i<lines.size();){
        std::string page;
        for(int row=0;row<rows&&i<lines.size();++row,++i){
            if(row==rows-1||i+1==lines.size()){
                const auto tail=getRenderedLines(font,lines[i],std::max(1,width-22));
                if(tail.size()>1){
                    lines[i]=tail.front();
                    lines.insert(lines.begin()+i+1,tail.begin()+1,tail.end());
                }
            }
            if(row)page+='\n';page+=lines[i];
        }
        pages.push_back(std::move(page));
    }
    return pages.empty()?std::vector<std::string>{text}:pages;
}
}
