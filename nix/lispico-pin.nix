rec {
  commit = "7067d101f06a3bb392dc580aabf4774dd027e157";
  hash = "sha256:07cdl4vxq6wlhjh3iykzkaz424ry4rn4gg1hyh3zdxsnkmz40m21";
  url = "https://github.com/unclechu/lispico/archive/${commit}.tar.gz";
  pin = builtins.fetchTarball { inherit url; sha256 = hash; };
}
