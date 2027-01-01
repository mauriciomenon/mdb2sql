export namespace backend {
	
	export class ColumnSchema {
	    name: string;
	    type: string;
	    null: string;
	    decl: string;
	    key: number;
	
	    static createFrom(source: any = {}) {
	        return new ColumnSchema(source);
	    }
	
	    constructor(source: any = {}) {
	        if ('string' === typeof source) source = JSON.parse(source);
	        this.name = source["name"];
	        this.type = source["type"];
	        this.null = source["null"];
	        this.decl = source["decl"];
	        this.key = source["key"];
	    }
	}
	export class Filter {
	    column: string;
	    value: any;
	
	    static createFrom(source: any = {}) {
	        return new Filter(source);
	    }
	
	    constructor(source: any = {}) {
	        if ('string' === typeof source) source = JSON.parse(source);
	        this.column = source["column"];
	        this.value = source["value"];
	    }
	}
	export class QueryResult {
	    columns: string[];
	    rows: any[];
	    more: boolean;
	    decimal: string[];
	    ms: number;
	
	    static createFrom(source: any = {}) {
	        return new QueryResult(source);
	    }
	
	    constructor(source: any = {}) {
	        if ('string' === typeof source) source = JSON.parse(source);
	        this.columns = source["columns"];
	        this.rows = source["rows"];
	        this.more = source["more"];
	        this.decimal = source["decimal"];
	        this.ms = source["ms"];
	    }
	}
	export class TableHits {
	    table: string;
	    rows: number;
	
	    static createFrom(source: any = {}) {
	        return new TableHits(source);
	    }
	
	    constructor(source: any = {}) {
	        if ('string' === typeof source) source = JSON.parse(source);
	        this.table = source["table"];
	        this.rows = source["rows"];
	    }
	}
	export class TermHit {
	    term: string;
	    table: string;
	    rows: number;
	
	    static createFrom(source: any = {}) {
	        return new TermHit(source);
	    }
	
	    constructor(source: any = {}) {
	        if ('string' === typeof source) source = JSON.parse(source);
	        this.term = source["term"];
	        this.table = source["table"];
	        this.rows = source["rows"];
	    }
	}
	export class TermStep {
	    terms: string[];
	    contains: boolean;
	
	    static createFrom(source: any = {}) {
	        return new TermStep(source);
	    }
	
	    constructor(source: any = {}) {
	        if ('string' === typeof source) source = JSON.parse(source);
	        this.terms = source["terms"];
	        this.contains = source["contains"];
	    }
	}
	export class TermsResult {
	    terms: string[];
	    repeated: number;
	    hits: TermHit[];
	    tables: TableHits[];
	    notFound: string[];
	    before?: TermStep[];
	    marks?: Record<string, Array<any>>;
	
	    static createFrom(source: any = {}) {
	        return new TermsResult(source);
	    }
	
	    constructor(source: any = {}) {
	        if ('string' === typeof source) source = JSON.parse(source);
	        this.terms = source["terms"];
	        this.repeated = source["repeated"];
	        this.hits = this.convertValues(source["hits"], TermHit);
	        this.tables = this.convertValues(source["tables"], TableHits);
	        this.notFound = source["notFound"];
	        this.before = this.convertValues(source["before"], TermStep);
	        this.marks = source["marks"];
	    }
	
		convertValues(a: any, classs: any, asMap: boolean = false): any {
		    if (!a) {
		        return a;
		    }
		    if (a.slice && a.map) {
		        return (a as any[]).map(elem => this.convertValues(elem, classs));
		    } else if ("object" === typeof a) {
		        if (asMap) {
		            for (const key of Object.keys(a)) {
		                a[key] = new classs(a[key]);
		            }
		            return a;
		        }
		        return new classs(a);
		    }
		    return a;
		}
	}
	export class Written {
	    path: string;
	    count: number;
	    rows: boolean;
	    cut: number;
	
	    static createFrom(source: any = {}) {
	        return new Written(source);
	    }
	
	    constructor(source: any = {}) {
	        if ('string' === typeof source) source = JSON.parse(source);
	        this.path = source["path"];
	        this.count = source["count"];
	        this.rows = source["rows"];
	        this.cut = source["cut"];
	    }
	}

}

export namespace main {
	
	export class AppInfo {
	    version: string;
	    commit: string;
	    buildTime: string;
	    go: string;
	    wails: string;
	    webview: string;
	    duckdb: string;
	    sqlite: string;
	    mdbtools: string;
	
	    static createFrom(source: any = {}) {
	        return new AppInfo(source);
	    }
	
	    constructor(source: any = {}) {
	        if ('string' === typeof source) source = JSON.parse(source);
	        this.version = source["version"];
	        this.commit = source["commit"];
	        this.buildTime = source["buildTime"];
	        this.go = source["go"];
	        this.wails = source["wails"];
	        this.webview = source["webview"];
	        this.duckdb = source["duckdb"];
	        this.sqlite = source["sqlite"];
	        this.mdbtools = source["mdbtools"];
	    }
	}
	export class DisplayWarning {
	    text: string;
	    missing: string;
	    distro: string;
	    command: string;
	    help: string;
	
	    static createFrom(source: any = {}) {
	        return new DisplayWarning(source);
	    }
	
	    constructor(source: any = {}) {
	        if ('string' === typeof source) source = JSON.parse(source);
	        this.text = source["text"];
	        this.missing = source["missing"];
	        this.distro = source["distro"];
	        this.command = source["command"];
	        this.help = source["help"];
	    }
	}
	export class TermPrefs {
	    match: string;
	    scope: string;
	    ignoreBlank: boolean;
	    ignoreDash: boolean;
	
	    static createFrom(source: any = {}) {
	        return new TermPrefs(source);
	    }
	
	    constructor(source: any = {}) {
	        if ('string' === typeof source) source = JSON.parse(source);
	        this.match = source["match"];
	        this.scope = source["scope"];
	        this.ignoreBlank = source["ignoreBlank"];
	        this.ignoreDash = source["ignoreDash"];
	    }
	}
	export class Bootstrap {
	    theme: string;
	    language: string;
	    showNull: boolean;
	    searchScope: string;
	    rows: string;
	    termPrefs: TermPrefs;
	    log: string[];
	    display?: DisplayWarning;
	    startupPath: string;
	
	    static createFrom(source: any = {}) {
	        return new Bootstrap(source);
	    }
	
	    constructor(source: any = {}) {
	        if ('string' === typeof source) source = JSON.parse(source);
	        this.theme = source["theme"];
	        this.language = source["language"];
	        this.showNull = source["showNull"];
	        this.searchScope = source["searchScope"];
	        this.rows = source["rows"];
	        this.termPrefs = this.convertValues(source["termPrefs"], TermPrefs);
	        this.log = source["log"];
	        this.display = this.convertValues(source["display"], DisplayWarning);
	        this.startupPath = source["startupPath"];
	    }
	
		convertValues(a: any, classs: any, asMap: boolean = false): any {
		    if (!a) {
		        return a;
		    }
		    if (a.slice && a.map) {
		        return (a as any[]).map(elem => this.convertValues(elem, classs));
		    } else if ("object" === typeof a) {
		        if (asMap) {
		            for (const key of Object.keys(a)) {
		                a[key] = new classs(a[key]);
		            }
		            return a;
		        }
		        return new classs(a);
		    }
		    return a;
		}
	}
	

}

