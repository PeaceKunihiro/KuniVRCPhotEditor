#include "ViewerRuntime.h"
#include "V048Features.h"
#include <regex>
namespace {
bool ValidGroup(const std::wstring& id){static const std::wregex re(LR"(^grp_[0-9a-fA-F]{8}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{12}$)");return std::regex_match(id,re);}
std::wstring Canonical(std::wstring text){std::transform(text.begin(),text.end(),text.begin(),towlower);return text;}
}
std::vector<std::wstring> GroupIds(const std::wstring& tags){std::wistringstream stream(tags);std::wstring line;std::vector<std::wstring> ids;while(std::getline(stream,line)){auto a=line.find_first_not_of(L" \t\r"),b=line.find_last_not_of(L" \t\r");if(a==line.npos)continue;line=line.substr(a,b-a+1);const std::wstring prefix=L"【グループID】";if(line.find(prefix)!=0)continue;auto id=line.substr(prefix.size());if(ValidGroup(id)){id=Canonical(id);if(std::find(ids.begin(),ids.end(),id)==ids.end())ids.push_back(id);}}return ids;}
std::wstring GroupUrl(const std::wstring& id){return ValidGroup(id)?L"https://vrchat.com/home/group/"+Canonical(id):L"";}
MetadataEdit BuildAutomaticEdit(const EditableMetadata& existing,const stage3::Record& record,const stage3::Config& config){
    MetadataEdit edit;edit.stage3Xml=stage3::RecordXml(record,config.saveUserIds);
    static const std::wregex worldId(LR"(^wrld_[0-9a-fA-F]{8}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{12}$)");bool consistent=std::regex_match(record.world,worldId)&&(existing.values[3].empty()||existing.values[3]==record.world);
    if(consistent){if(existing.values[2].empty()&&!record.worldName.empty()){edit.actions[2]=EditAction::Set;edit.values[2]=record.worldName;}if(existing.values[3].empty()&&!record.world.empty()){edit.actions[3]=EditAction::Set;edit.values[3]=record.world;}}
    if(config.saveGroupIds&&ValidGroup(record.group)){auto ids=GroupIds(existing.values[5]);auto id=Canonical(record.group);if(std::find(ids.begin(),ids.end(),id)==ids.end()){edit.actions[5]=EditAction::Append;edit.values[5]=L"【グループID】"+id;}}
    return edit;
}
#ifdef KUNI_ENABLE_TESTS
#include "Tests/PersonSettingsTests.inl"
#endif
