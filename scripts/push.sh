git config --global http.proxy http://192.168.36.184:7897
git config --global https.proxy http://192.168.36.184:7897
git push origin master
git config --global --unset-all http.proxy
git config --global --unset-all https.proxy