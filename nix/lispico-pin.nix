rec {
  commit = "416c98fe15fcab9e4ce36cf65a0399695ab02210";
  hash = "sha256:050q7lfi52b0xawx5qdagh5jp2p1nxkgzcrhy39p8a6505s7imwx";
  url = "https://github.com/unclechu/lispico/archive/${commit}.tar.gz";
  pin = builtins.fetchTarball { inherit url; sha256 = hash; };
}
