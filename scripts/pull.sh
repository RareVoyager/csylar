git config --global http.proxy http://192.168.36.183:7897
git config --global https.proxy http://192.168.36.183:7897
git pull --rebase origin master
git config --global --unset-all http.proxy
git config --global --unset-all https.proxy