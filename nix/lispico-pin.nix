rec {
  commit = "dde2d9035b99df3212f64e8c52228a9ba6695a03";
  hash = "sha256:1j53kj6fskwnk8as8h5yjfpwqxykzs333rnnrv5ld0q5gw5q08al";
  url = "https://github.com/unclechu/lispico/archive/${commit}.tar.gz";
  pin = builtins.fetchTarball { inherit url; sha256 = hash; };
}
