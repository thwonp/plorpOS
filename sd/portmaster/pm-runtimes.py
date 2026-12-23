# For a port started before PortMaster was ever opened (plorpos-0spp.54.1;
# pm-run.sh runs it from PortMaster's folder). The port's own harbourmaster
# call comes under the name ROCKNIX, whose first run copies ROCKNIX's system
# PortMaster and dies, and it fetches no runtime list (--no-check). Both done
# here, under the system's own name. Only the list: no port images (115 MB),
# and the source files stay never fetched, so PortMaster's first opening does
# all of that as usual.
import runpy

runpy.run_path("harbourmaster")  # unpacks pylibs and puts them on sys.path
from harbourmaster.cli import ConsoleCallback, HarbourMaster, make_temp_directory

config = {"quiet": True, "no-check": True, "offline": False, "debug": False}
with make_temp_directory() as tmp:
    hm = HarbourMaster(config, temp_dir=tmp, callback=ConsoleCallback(config))
    for source in hm.sources.values():
        source._update_images = source._load_images = source.save = lambda: None
        source.update()
