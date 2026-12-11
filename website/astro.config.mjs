// @ts-check
import { defineConfig } from 'astro/config';
import starlight from '@astrojs/starlight';

// The URL of the website is provided by the GitHub Pages workflow (which also handles custom domains),
// the default values correspond to https://ircam-rnd.github.io/sake.
export default defineConfig({
	site: process.env.SITE_URL || 'https://ircam-rnd.github.io',
	base: process.env.BASE_PATH ?? '/sake',
	integrations: [
		starlight({
			title: 'Sake',
			description: 'Sake gives AI assistants access to the documentation of music software and musical practices.',
			logo: { src: './src/assets/generated/icon.png' },
			favicon: '/media/generated/icon.png',
			customCss: ['./src/styles/custom.css'],
			components: { Hero: './src/components/Hero.astro' },
			social: [{ icon: 'github', label: 'GitHub', href: 'https://github.com/Ircam-RnD/sake' }],
			editLink: { baseUrl: 'https://github.com/Ircam-RnD/sake/edit/main/website/' },
			lastUpdated: true,
			sidebar: [
				{ label: 'Home', link: '/' },
				{
					label: 'Get Started',
					items: [
						{ label: 'Download', slug: 'download' },
						{ label: 'Manual', slug: 'manual' },
						{ label: 'Collections', slug: 'collections' },
					],
				},
				{
					label: 'Community',
					items: [
						{ label: 'Support and Feedback', slug: 'support' },
						{ label: 'About', slug: 'about' },
					],
				},
			],
		}),
	],
});
