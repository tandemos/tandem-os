# checks everything the installer would fetch, writes nothing to any disk
import sys,os,json,types
sys.path.insert(0,os.getcwd())
import main,stub,osinstall
from util import split_ver
si=types.SimpleNamespace(chip_id=0x8132,board_id=0x2a,device_class="j773gap",sys_firmware="mBoot-20457.61.1",macos_ver="27.3.1",sfr_full_ver="26.3.91.0.0,0")
m=main.InstallerMain.__new__(main.InstallerMain); m.sysinfo=si; m.expert=False; m.device=main.DEVICES["j773gap"]
t=json.load(open("installer_data.json"))["os_list"][0]
ip=m.choose_ipsw(t["supported_fw"]); s=stub.StubInstaller(si,None,None); s.load_ipsw(ip); s.get_paths=lambda:None; i=s.load_identity()
names=set(s.pkg.namelist()); miss=[]; size=0
for k,v in i["Manifest"].items():
    if k in ("BaseSystem","OS","Ap,SystemVolumeCanonicalMetadata","RestoreRamDisk","RestoreTrustCache") or k.startswith("Cryptex"): continue
    p=v["Info"]["Path"]; (miss.append(p) if p not in names else None); size+=s.pkg.getinfo(p).file_size if p in names else 0
for p in ("SystemVersion.plist","PlatformSupport.plist","RestoreVersion.plist","usr/standalone/bootcaches.plist","BootabilityBundle/Restore/Firmware/Bootability.dmg.trustcache"):
    if p not in names: miss.append(p)
for d in ("BootabilityBundle/Restore/Bootability",f"Firmware/Manifests/restore/{s.variant}/"):
    if not any(n.startswith(d) for n in names): miss.append(d)
b=i["Manifest"]["BaseSystem"]["Info"]["Path"]; print("missing:",miss); print("firmware MB",size>>20,"recovery MB",s.pkg.getinfo(b).file_size>>20,i["Info"].get("ContentEncoding"))
if i["Info"].get("ContentEncoding")=="aea": k,n=s.process_aea_header(b); print("recovery key ok",len(k)>0,"unpacked MB",n>>20)
o=osinstall.OSInstaller(None,{},t); print("needs",o.min_size,o.needs_firmware,"boot file",os.path.getsize("boot/"+t["boot_object"]))
