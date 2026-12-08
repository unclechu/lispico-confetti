rec {
  commit = "31d1841360b4798ec7776d76e4cb8087261f98f1";
  hash = "sha256:17hg961gdq33kzaf2pq04f9wby9fk0a8ibbvb34l9mqqb6s8f87v";
  url = "https://github.com/unclechu/lispico/archive/${commit}.tar.gz";
  pin = builtins.fetchTarball { inherit url; sha256 = hash; };
}
