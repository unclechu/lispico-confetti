rec {
  commit = "e02dedb38cdbab6a6bfabbe2b86ae8a7eafef2a8";
  hash = "sha256:05fc881cqzrmdr5mf32bjzd0vb87smn10anb94yi9w3bm92sji6a";
  url = "https://github.com/unclechu/lispico/archive/${commit}.tar.gz";
  pin = builtins.fetchTarball { inherit url; sha256 = hash; };
}
