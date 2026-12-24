using Arcsec.Services;

namespace Arcsec.Models;
public sealed class IntegrationPreferences
{
    public bool UnifiedSwitcher {get;private set;}
    public bool DirectDrops {get;private set;}
    public bool TransferToasts {get;private set;}
    public bool SwitcherList {get;private set;}
    public static IntegrationPreferences Load()=>new(){
        UnifiedSwitcher=ProfileStore.ReadAppOption("unifiedSwitcher"),
        DirectDrops=ProfileStore.ReadAppOption("directDrops"),
        TransferToasts=ProfileStore.ReadAppOption("transferToasts",true),SwitcherList=ProfileStore.ReadAppOption("switcherList")};
    public void Save(bool switcher,bool drops,bool toasts,bool list)
    {
        ProfileStore.SaveAppOption("unifiedSwitcher",switcher);
        ProfileStore.SaveAppOption("directDrops",drops);
        ProfileStore.SaveAppOption("transferToasts",toasts);
        ProfileStore.SaveAppOption("switcherList",list);
        UnifiedSwitcher=switcher;DirectDrops=drops;TransferToasts=toasts;SwitcherList=list;
    }
}
