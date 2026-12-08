rec {
  commit = "6a26f70e20298b62335fb14e9c050e45dad3d7e0";
  hash = "sha256:0q17lpvc9cws4gwhszadhfdxas3gzhl7i1yp1z82jvxgnp5ynr07";
  url = "https://github.com/unclechu/lispico/archive/${commit}.tar.gz";
  pin = builtins.fetchTarball { inherit url; sha256 = hash; };
}
