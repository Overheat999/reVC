@echo off
rem american.gxt is the English text with the Chinese UI on top. american.txt is the original
rem game's text and not what american.gxt is built from: building from it would drop the
rem Chinese UI and the entries added since.
python gxt_tool.py build american_en.json "../../gamefiles/TEXT/american.gxt" zh_cn_ui.json
gxt -g VC -i "french.txt" -o "../../gamefiles/TEXT/french.gxt"
gxt -g VC -i "german.txt" -o "../../gamefiles/TEXT/german.gxt"
gxt -g VC -i "italian.txt" -o "../../gamefiles/TEXT/italian.gxt"
gxt -g VC -i "spanish.txt" -o "../../gamefiles/TEXT/spanish.gxt"
