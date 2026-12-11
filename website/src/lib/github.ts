// Helpers to retrieve the releases of Sake from GitHub when the website is built.
// The requests are optional: if they fail (offline, rate limit...), the pages fall back to static links.

export const repositoryUrl = 'https://github.com/Ircam-RnD/sake';
export const resourcesRepositoryUrl = 'https://github.com/Ircam-RnD/agentic-composition-rag-resources';

export interface ReleaseAsset {
	name: string;
	browser_download_url: string;
}

export interface Release {
	tag_name: string;
	html_url: string;
	published_at: string;
	prerelease: boolean;
	draft: boolean;
	assets?: ReleaseAsset[];
}

// The files of a release (cmake/SakePackaging.cmake and the release workflow): the identifier of the file, its name
// in the releases, and the extension that identifies it in the releases whose names contained the version
export const files = {
	macos: { name: 'Sake-macOS.pkg', extension: '.pkg' },
	windows: { name: 'Sake-Windows.msi', extension: '.msi' },
	deb: { name: 'Sake-Linux.deb', extension: '.deb' },
	archive: { name: 'Sake-Linux.tar.gz', extension: '.tar.gz' },
	extension: { name: 'Sake.mcpb', extension: '.mcpb' },
} as const;

export type FileId = keyof typeof files;

const cache = new Map<string, Promise<unknown>>();

async function fetchJson<T>(url: string): Promise<T | null> {
	const headers: Record<string, string> = { Accept: 'application/vnd.github+json' };
	const token = process.env.GITHUB_TOKEN;
	if (token) {
		headers.Authorization = `Bearer ${token}`;
	}
	try {
		const response = await fetch(url, { headers });
		if (!response.ok) {
			throw new Error(`${response.status} ${response.statusText}`);
		}
		return (await response.json()) as T;
	} catch (error) {
		console.warn(`[github] cannot fetch ${url}: ${error}`);
		return null;
	}
}

function cached<T>(url: string): Promise<T | null> {
	if (!cache.has(url)) {
		cache.set(url, fetchJson<T>(url));
	}
	return cache.get(url) as Promise<T | null>;
}

// Gets the release to download: the latest release, or the most recent pre-release while no release is published.
// Returns null if the releases cannot be retrieved.
export async function getRelease(): Promise<Release | null> {
	const releases = await cached<Release[]>('https://api.github.com/repos/Ircam-RnD/sake/releases?per_page=30');
	if (!Array.isArray(releases)) {
		return null;
	}
	const published = releases.filter((release) => !release.draft);
	return published.find((release) => !release.prerelease) ?? published[0] ?? null;
}

// Gets the download URL of a file of the release to download, or the link to the file of the latest release if the
// releases cannot be retrieved (or if the release doesn't contain the file)
export async function getDownloadUrl(id: FileId): Promise<string> {
	const file = files[id];
	const release = await getRelease();
	const assets = release?.assets ?? [];
	const asset =
		assets.find((candidate) => candidate.name === file.name) ??
		assets.find((candidate) => candidate.name.endsWith(file.extension));
	return asset?.browser_download_url ?? `${repositoryUrl}/releases/latest/download/${file.name}`;
}
