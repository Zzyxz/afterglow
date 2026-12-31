# whole_networks.py nr_pe_session.cpp: a network of a new size is always built whole, in memory of its own.
# The tree's shortcut (a runtime made inside the frame in a smaller network's memory, for games that change their size all the
# time) ran 312 ms a frame at 2560 x 1440 where a whole network runs 14. Called by build.sh; running it twice changes nothing.
import sys
p = sys.argv[1]; t = open(p, newline="").read(); n = "\r\n" if "\r\n" in t else "\n"
note = "    return false;   // Afterglow: whole networks only (devtools/mochi/whole_networks.py)" + n
head = "bool Session::Impl::inframe(uint32_t w, uint32_t h, VkFormat f, std::shared_ptr<const RuntimeCore>* tried) {" + n
if note not in t:
    if t.count(head) != 1: sys.exit("whole_networks.py: inframe() not found, the tree has changed")
    open(p, "w", newline="").write(t.replace(head, head + note))
