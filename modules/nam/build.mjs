// SPDX-License-Identifier: GPL-3.0-only
import {readFile,writeFile} from "node:fs/promises";
import {packNamBank,readCapture} from "../../web/nam.js";

const [engine,output]=process.argv.slice(2);
const model=readCapture(await readFile(new URL("reference.namb",import.meta.url)),"Reference.namb");
await writeFile(output,packNamBank(await readFile(engine),[model],{factory:true}));
