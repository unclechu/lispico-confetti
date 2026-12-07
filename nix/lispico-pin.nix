rec {
  commit = "dccdbcbd9d398fc39e73f585092fde27341eaf3f";
  hash = "sha256:0qmcmascnks70ncg6kf0kjq3fqy2q30sc1r88lpg6rh8lss943fz";
  url = "https://github.com/unclechu/lispico/archive/${commit}.tar.gz";
  pin = builtins.fetchTarball { inherit url; sha256 = hash; };
}
